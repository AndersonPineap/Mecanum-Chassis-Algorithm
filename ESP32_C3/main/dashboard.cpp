#include "dashboard.hpp"
#include "bridge.hpp"
#include "bridge_protocol.hpp"

#include <cinttypes>
#include <cstdio>
#include <cstring>

#include "esp_check.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_random.h"

extern const char dashboardHtml[] asm("_binary_dashboard_html_start");
extern const char dashboardCss[] asm("_binary_dashboard_css_start");
extern const char dashboardJs[] asm("_binary_dashboard_js_start");

namespace wireless {
namespace {

char dashboardHost[16];
char dashboardHostWithPort[20];
uint32_t serialBoot = 0;

bool validHost(httpd_req_t* request)
{
    char host[32];
    return httpd_req_get_hdr_value_str(request, "Host", host, sizeof(host)) == ESP_OK
        && (std::strcmp(host, dashboardHost) == 0
            || std::strcmp(host, dashboardHostWithPort) == 0);
}

esp_err_t asset(httpd_req_t* request, const char* content, const char* mime)
{
    if (!validHost(request)) {
        return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, nullptr);
    }
    httpd_resp_set_type(request, mime);
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, content);
}

esp_err_t status(httpd_req_t* request)
{
    if (!validHost(request)) {
        return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, nullptr);
    }
    const auto state = dashboardState();
    const auto& t = state.telemetry;
    char json[320];
    // UART text is copied only after parsing a numeric status or PONG frame.
    const int size = std::snprintf(json, sizeof(json),
        "{\"online\":%s,\"stby\":%d,\"motor\":[%d,%d,%d,%d],"
        "\"servo\":[%d,%d,%d],\"rx\":%lu,\"tx\":%lu,"
        "\"lastRx\":\"%s\",\"lastTx\":\"%s\"}",
        state.online ? "true" : "false", t.standby,
        t.motors[0], t.motors[1], t.motors[2], t.motors[3],
        t.servos[0], t.servos[1], t.servos[2],
        static_cast<unsigned long>(state.rxBytes), static_cast<unsigned long>(state.txBytes),
        state.lastRx, state.lastTx);
    if (size < 0 || static_cast<std::size_t>(size) >= sizeof(json)) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, nullptr);
    }
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, json, size);
}

bool validControl(httpd_req_t* request)
{
    // A cross-origin browser cannot send this header without a CORS preflight.
    char control[8];
    return validHost(request)
        && httpd_req_get_hdr_value_str(request, "X-Mecanum-Control", control, sizeof(control)) == ESP_OK
        && std::strcmp(control, "1") == 0;
}

esp_err_t readBody(httpd_req_t* request, char* body, std::size_t capacity)
{
    if (request->content_len == 0 || request->content_len > capacity) {
        httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, nullptr);
        return ESP_FAIL;
    }
    int received = 0;
    while (received < static_cast<int>(request->content_len)) {
        const int count = httpd_req_recv(request, body + received, request->content_len - received);
        if (count <= 0) {
            return ESP_FAIL;
        }
        received += count;
    }
    return ESP_OK;
}

esp_err_t motion(httpd_req_t* request)
{
    if (!validControl(request)) {
        return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, nullptr);
    }
    char body[12];
    if (readBody(request, body, sizeof(body)) != ESP_OK) {
        return ESP_FAIL;
    }
    chassis::Jog jog;
    if (!chassis::parseJog(std::string_view(body, request->content_len), jog)) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, nullptr);
    }
    if (jog.direction != 'S' && !dashboardState().online) {
        httpd_resp_set_status(request, "503 Service Unavailable");
        return httpd_resp_sendstr(request, "STM32 telemetry offline");
    }
    submitJog(jog);
    httpd_resp_set_status(request, "204 No Content");
    return httpd_resp_send(request, nullptr, 0);
}

esp_err_t serialRead(httpd_req_t* request)
{
    if (!validHost(request)) {
        return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, nullptr);
    }
    uint32_t after = 0;
    if (httpd_req_get_url_query_len(request) != 0) {
        char query[24], cursor[12];
        if (httpd_req_get_url_query_str(request, query, sizeof(query)) != ESP_OK
            || httpd_query_key_value(query, "after", cursor, sizeof(cursor)) != ESP_OK
            || !chassis::parseInteger(cursor, after)) {
            return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, nullptr);
        }
    }
    SerialPage result;
    copySerialPage(after, result);
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    char json[192];
    int size = std::snprintf(json, sizeof(json), "{\"boot\":%" PRIu32 ",\"skipped\":%" PRIu32
                             ",\"more\":%s,\"entries\":[", serialBoot, result.skipped,
                             result.more ? "true" : "false");
    esp_err_t error = httpd_resp_send_chunk(request, json, size);
    for (std::size_t i = 0; i < result.count && error == ESP_OK; ++i) {
        const auto& entry = result.entries[i];
        constexpr char digits[] = "0123456789ABCDEF";
        char hex[sizeof(entry.bytes) * 2 + 1];
        for (std::size_t j = 0; j < entry.size; ++j) {
            hex[2 * j] = digits[entry.bytes[j] >> 4];
            hex[2 * j + 1] = digits[entry.bytes[j] & 0x0f];
        }
        hex[2 * entry.size] = '\0';
        size = std::snprintf(json, sizeof(json), "%s[%" PRIu32 ",%" PRIu32 ",\"%c\",\"%s\"]",
                             i == 0 ? "" : ",", entry.id, entry.ms, entry.direction, hex);
        error = httpd_resp_send_chunk(request, json, size);
    }
    if (error == ESP_OK) {
        error = httpd_resp_sendstr_chunk(request, "]}");
    }
    return error == ESP_OK ? httpd_resp_send_chunk(request, nullptr, 0) : error;
}

esp_err_t serialPing(httpd_req_t* request)
{
    if (!validControl(request)) {
        return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, nullptr);
    }
    char body[12];
    if (readBody(request, body, sizeof(body)) != ESP_OK) {
        return ESP_FAIL;
    }
    const std::string_view line(body, request->content_len);
    Ping ping{};
    if (!parsePing(line, ping) || ping.local) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "Expected PING,0-9999");
    }
    if (!submitLine({Link::web, 0}, line)) {
        httpd_resp_set_status(request, "503 Service Unavailable");
        return httpd_resp_sendstr(request, "Serial queue full");
    }
    httpd_resp_set_status(request, "202 Accepted");
    return httpd_resp_send(request, nullptr, 0);
}

} // namespace

void startDashboard(const char* address)
{
    std::snprintf(dashboardHost, sizeof(dashboardHost), "%s", address);
    std::snprintf(dashboardHostWithPort, sizeof(dashboardHostWithPort), "%s:80", address);
    serialBoot = esp_random();
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.recv_wait_timeout = 1;
    config.send_wait_timeout = 1;
    config.max_open_sockets = 3;
    config.lru_purge_enable = true;
    httpd_handle_t server = nullptr;
    ESP_ERROR_CHECK(httpd_start(&server, &config));
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = [](httpd_req_t* request) {
            return asset(request, dashboardHtml, "text/html; charset=utf-8");
        }, .user_ctx = nullptr},
        {.uri = "/dashboard.css", .method = HTTP_GET, .handler = [](httpd_req_t* request) {
            return asset(request, dashboardCss, "text/css; charset=utf-8");
        }, .user_ctx = nullptr},
        {.uri = "/dashboard.js", .method = HTTP_GET, .handler = [](httpd_req_t* request) {
            return asset(request, dashboardJs, "text/javascript; charset=utf-8");
        }, .user_ctx = nullptr},
        {.uri = "/api/status", .method = HTTP_GET, .handler = status, .user_ctx = nullptr},
        {.uri = "/api/motion", .method = HTTP_POST, .handler = motion, .user_ctx = nullptr},
        {.uri = "/api/serial", .method = HTTP_GET, .handler = serialRead, .user_ctx = nullptr},
        {.uri = "/api/serial/ping", .method = HTTP_POST, .handler = serialPing, .user_ctx = nullptr},
    };
    for (const auto& route : routes) {
        ESP_ERROR_CHECK(httpd_register_uri_handler(server, &route));
    }
    ESP_LOGI("dashboard", "Open http://%s/", address);
}

} // namespace wireless
