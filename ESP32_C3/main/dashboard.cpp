#include "dashboard.hpp"
#include "bridge.hpp"

#include <cstdio>
#include <cstring>

#include "esp_check.h"
#include "esp_http_server.h"
#include "esp_log.h"

extern const char dashboardHtml[] asm("_binary_dashboard_html_start");

namespace wireless {
namespace {

char dashboardHost[16];
char dashboardHostWithPort[20];

bool validHost(httpd_req_t* request)
{
    char host[32];
    return httpd_req_get_hdr_value_str(request, "Host", host, sizeof(host)) == ESP_OK
        && (std::strcmp(host, dashboardHost) == 0
            || std::strcmp(host, dashboardHostWithPort) == 0);
}

esp_err_t page(httpd_req_t* request)
{
    if (!validHost(request)) {
        return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, nullptr);
    }
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    return httpd_resp_sendstr(request, dashboardHtml);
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

esp_err_t motion(httpd_req_t* request)
{
    // A cross-origin browser cannot send this header without a CORS preflight.
    char control[8];
    if (!validHost(request)
        || httpd_req_get_hdr_value_str(request, "X-Mecanum-Control", control, sizeof(control)) != ESP_OK
        || std::strcmp(control, "1") != 0) {
        return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, nullptr);
    }
    char body[12];
    if (request->content_len == 0 || request->content_len >= sizeof(body)) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, nullptr);
    }
    int received = 0;
    while (received < static_cast<int>(request->content_len)) {
        const int count = httpd_req_recv(request, body + received, request->content_len - received);
        if (count <= 0) {
            return ESP_FAIL;
        }
        received += count;
    }
    chassis::Jog jog;
    if (!chassis::parseJog(std::string_view(body, received), jog)) {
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

} // namespace

void startDashboard(const char* address)
{
    std::snprintf(dashboardHost, sizeof(dashboardHost), "%s", address);
    std::snprintf(dashboardHostWithPort, sizeof(dashboardHostWithPort), "%s:80", address);
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.recv_wait_timeout = 1;
    config.send_wait_timeout = 1;
    config.max_open_sockets = 3;
    config.lru_purge_enable = true;
    httpd_handle_t server = nullptr;
    ESP_ERROR_CHECK(httpd_start(&server, &config));
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = page, .user_ctx = nullptr},
        {.uri = "/api/status", .method = HTTP_GET, .handler = status, .user_ctx = nullptr},
        {.uri = "/api/motion", .method = HTTP_POST, .handler = motion, .user_ctx = nullptr},
    };
    for (const auto& route : routes) {
        ESP_ERROR_CHECK(httpd_register_uri_handler(server, &route));
    }
    ESP_LOGI("dashboard", "Open http://%s/", address);
}

} // namespace wireless
