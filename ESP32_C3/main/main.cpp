#include "bridge.hpp"
#include "bridge_protocol.hpp"
#include "wifi_link.hpp"

#include <atomic>
#include <cinttypes>
#include <cstdio>

#include "ble_uart.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "nimble/nimble_npl.h"
#include "nimble/nimble_port.h"
#include "nvs_flash.h"

namespace wireless {
namespace {

constexpr char tag[] = "ble_link";

struct BleReply {
    uint32_t session;
    Reply reply;
};

LineBuffer bleLines;
std::atomic<uint32_t> activeSession{0};
uint32_t nextSession = 0;
QueueHandle_t bleReplies;
ble_npl_event dispatchEvent{};
std::atomic<bool> dispatchScheduled{false};

void notifyBle(uint32_t session, const Reply& reply)
{
    if (isBlePeerCurrent(session)) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(reply.data);
        if (ble_uart_tx(bytes, reply.size) != BLE_UART_OK) {
            ESP_LOGW(tag, "BLE notification could not be sent");
        }
    }
}

void dispatchBleReplies(ble_npl_event*)
{
    // The NimBLE host task also runs connect and disconnect callbacks.
    dispatchScheduled = false;
    BleReply item{};
    while (xQueueReceive(bleReplies, &item, 0) == pdTRUE) {
        notifyBle(item.session, item.reply);
    }
}

void onBleReceive(const uint8_t* bytes, std::size_t size)
{
    const uint32_t session = activeSession;
    if (session == 0) {
        return;
    }
    submitBlePreview(session, bytes, size);
    if (std::string_view(reinterpret_cast<const char*>(bytes), size).substr(0, 5) == "PING,") {
        // A new diagnostic command can follow a plain write with no line ending.
        bleLines.reset();
    }
    bool queueFull = false;
    bleLines.feed(bytes, size, [&](std::string_view line) {
        if (line.substr(0, 5) == "PING," && !submitLine({Link::ble, session}, line)) {
            queueFull = true;
        }
    });
    if (queueFull) {
        constexpr Reply busy{"ERR,BUSY\n", sizeof("ERR,BUSY\n") - 1};
        notifyBle(session, busy);
    }
}

void onBleEvent(const ble_uart_evt_t* event)
{
    switch (event->id) {
    case BLE_UART_EVT_CONNECTED:
        bleLines.reset();
        if (++nextSession == 0) {
            ++nextSession;
        }
        activeSession = nextSession;
        break;
    case BLE_UART_EVT_DISCONNECTED:
        activeSession = 0;
        bleLines.reset();
        break;
    case BLE_UART_EVT_PASSKEY_DISPLAY:
        ESP_LOGI(tag, "BLE pairing passkey: %06" PRIu32, event->passkey.passkey);
        break;
    case BLE_UART_EVT_PAIRING_FAILED:
        ESP_LOGW(tag, "BLE pairing failed");
        break;
    default:
        break;
    }
}

void startBle(const char* deviceName)
{
    ble_uart_config_t config{};
    config.encrypted = true;
    config.device_name = deviceName;
    config.ble_uart_on_rx = onBleReceive;
    config.on_event = onBleEvent;
    ESP_ERROR_CHECK(ble_uart_install(&config) == BLE_UART_OK ? ESP_OK : ESP_FAIL);
    bleReplies = xQueueCreate(12, sizeof(BleReply));
    ESP_ERROR_CHECK(bleReplies ? ESP_OK : ESP_ERR_NO_MEM);
    ble_npl_event_init(&dispatchEvent, dispatchBleReplies, nullptr);
    ESP_ERROR_CHECK(ble_uart_open() == BLE_UART_OK ? ESP_OK : ESP_FAIL);
    ESP_LOGI(tag, "Advertising as %s", deviceName);
}

} // namespace

bool isBlePeerCurrent(uint32_t session)
{
    return session != 0 && activeSession == session;
}

bool hasBlePeer()
{
    return activeSession != 0;
}

void sendBleReply(uint32_t session, const Reply& reply)
{
    const BleReply item{session, reply};
    if (xQueueSend(bleReplies, &item, 0) != pdTRUE) {
        ESP_LOGW(tag, "Dropping reply because the BLE client is not keeping up");
    } else if (!dispatchScheduled.exchange(true)) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &dispatchEvent);
    }
}

} // namespace wireless

extern "C" void app_main()
{
    ESP_ERROR_CHECK(nvs_flash_init());
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP));
    char name[20];
    std::snprintf(name, sizeof(name), "Mecanum-%02X%02X", mac[4], mac[5]);

    wireless::startBridge();
    wireless::startWifi(name);
    wireless::startBle(name);
}
