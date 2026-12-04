#include "wifi_link.hpp"
#include "bridge.hpp"
#include "bridge_protocol.hpp"
#include "dashboard.hpp"

#include <atomic>
#include <cerrno>
#include <cstring>
#include <cstdio>

#include "bootloader_random.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "nvs.h"

namespace wireless {
namespace {

constexpr char tag[] = "wifi_link";
constexpr uint16_t port = 3333;

struct TcpReply {
    uint32_t session;
    Reply reply;
};

std::atomic<uint32_t> activeSession{0};
std::atomic<bool> stationConnected{false};
QueueHandle_t tcpReplies;

void onStationConnected(void*, esp_event_base_t, int32_t, void*)
{
    stationConnected = true;
}

void onStationDisconnected(void*, esp_event_base_t, int32_t, void*)
{
    stationConnected = false;
    activeSession = 0;
    submitJog({});
}

void loadPassword(char (&password)[25])
{
    nvs_handle_t storage;
    ESP_ERROR_CHECK(nvs_open("wireless", NVS_READWRITE, &storage));
    std::size_t size = sizeof(password);
    const esp_err_t result = nvs_get_str(storage, "ap_password", password, &size);
    if (result == ESP_ERR_NVS_NOT_FOUND) {
        uint8_t bytes[12];
        constexpr char hex[] = "0123456789abcdef";
        // Collect entropy before either radio starts using the ADC.
        bootloader_random_enable();
        esp_fill_random(bytes, sizeof(bytes));
        bootloader_random_disable();
        for (std::size_t i = 0; i < sizeof(bytes); ++i) {
            password[2 * i] = hex[bytes[i] >> 4];
            password[2 * i + 1] = hex[bytes[i] & 0x0f];
        }
        password[24] = '\0';
        ESP_ERROR_CHECK(nvs_set_str(storage, "ap_password", password));
        ESP_ERROR_CHECK(nvs_commit(storage));
    } else {
        ESP_ERROR_CHECK(result);
    }
    nvs_close(storage);
}

bool sendAll(int client, const char* data, std::size_t size)
{
    while (size > 0) {
        const int count = send(client, data, size, 0);
        if (count <= 0) {
            return false;
        }
        data += count;
        size -= count;
    }
    return true;
}

bool flushReplies(int client, uint32_t session)
{
    TcpReply item{};
    while (xQueueReceive(tcpReplies, &item, 0) == pdTRUE) {
        if (item.session == session && !sendAll(client, item.reply.data, item.reply.size)) {
            return false;
        }
    }
    return true;
}

void serveClient(int client, uint32_t session)
{
    const timeval sendTimeout{0, 250000};
    if (setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &sendTimeout, sizeof(sendTimeout)) < 0) {
        ESP_LOGW(tag, "Setting TCP send timeout failed: %d", errno);
        return;
    }
    LineBuffer lines;
    char bytes[128];
    while (isTcpPeerCurrent(session) && flushReplies(client, session)) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(client, &readSet);
        timeval timeout{0, 20000};
        const int ready = select(client + 1, &readSet, nullptr, nullptr, &timeout);
        if (ready < 0) {
            return;
        }
        if (ready == 0) {
            continue;
        }
        const int count = recv(client, bytes, sizeof(bytes), 0);
        if (count <= 0) {
            return;
        }
        bool queueFull = false;
        lines.feed(bytes, count, [&](std::string_view line) {
            if (!submitLine({Link::tcp, session}, line)) {
                queueFull = true;
            }
        });
        constexpr char busy[] = "ERR,BUSY\n";
        if (queueFull && !sendAll(client, busy, sizeof(busy) - 1)) {
            return;
        }
    }
}

void tcpTask(void*)
{
    const int listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener >= 0) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0
            && listen(listener, 1) == 0) {
            ESP_LOGI(tag, "TCP server listening on port %u", port);
            uint32_t session = 0;
            for (;;) {
                const int client = accept(listener, nullptr, nullptr);
                if (client < 0) {
                    ESP_LOGW(tag, "TCP accept failed: %d", errno);
                    vTaskDelay(pdMS_TO_TICKS(100));
                    continue;
                }
                if (++session == 0) {
                    ++session;
                }
                activeSession = session;
                serveClient(client, session);
                activeSession = 0;
                close(client);
            }
        }
        const int error = errno;
        close(listener);
        ESP_LOGE(tag, "TCP server bind/listen failed: %d", error);
    } else {
        ESP_LOGE(tag, "TCP socket creation failed: %d", errno);
    }
    vTaskDelete(nullptr);
}

} // namespace

void startWifi(const char* networkName)
{
    char password[25];
    loadPassword(password);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t* netif = esp_netif_create_default_wifi_ap();
    ESP_ERROR_CHECK(netif ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED,
                                               onStationConnected, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED,
                                               onStationDisconnected, nullptr));

    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));

    wifi_config_t wifi{};
    wifi.ap.ssid_len = std::strlen(networkName);
    std::memcpy(wifi.ap.ssid, networkName, wifi.ap.ssid_len);
    std::memcpy(wifi.ap.password, password, sizeof(password));
    wifi.ap.channel = 1;
    wifi.ap.authmode = WIFI_AUTH_WPA2_PSK;
    wifi.ap.max_connection = 1;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi));
    ESP_ERROR_CHECK(esp_wifi_start());

    esp_netif_ip_info_t ip{};
    ESP_ERROR_CHECK(esp_netif_get_ip_info(netif, &ip));
    ESP_LOGI(tag, "SSID: %s | password: %s | TCP: " IPSTR ":%u",
             networkName, password, IP2STR(&ip.ip), port);
    char address[16];
    std::snprintf(address, sizeof(address), IPSTR, IP2STR(&ip.ip));
    startDashboard(address);

    tcpReplies = xQueueCreate(12, sizeof(TcpReply));
    ESP_ERROR_CHECK(tcpReplies ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreate(tcpTask, "tcp_bridge", 4096, nullptr, 4, nullptr)
                    == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}

bool isTcpPeerCurrent(uint32_t session)
{
    return session != 0 && activeSession == session;
}

bool hasWifiStation()
{
    return stationConnected;
}

void sendTcpReply(uint32_t session, const Reply& reply)
{
    if (isTcpPeerCurrent(session)) {
        const TcpReply item{session, reply};
        if (xQueueSend(tcpReplies, &item, 0) != pdTRUE) {
            ESP_LOGW(tag, "Dropping reply because the TCP client is not keeping up");
        }
    }
}

} // namespace wireless
