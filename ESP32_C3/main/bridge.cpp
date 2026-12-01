#include "bridge.hpp"
#include "bridge_protocol.hpp"

#include <cinttypes>
#include <cstdio>
#include <cstring>

#include "driver/uart.h"
#include "esp_check.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace wireless {
namespace {

constexpr uart_port_t stmPort = UART_NUM_1;
constexpr TickType_t replyTimeout = pdMS_TO_TICKS(500);

struct Request {
    Peer peer;
    Ping ping;
    bool valid;
};

QueueHandle_t requests;
QueueHandle_t jogs;
QueueHandle_t dashboardStates;

struct TimedJog {
    chassis::Jog jog;
    TickType_t received;
};

bool sendFrame(DashboardState& state, const char* frame, int size)
{
    const int written = uart_write_bytes(stmPort, frame, size);
    if (written > 0) {
        state.txBytes += written;
    }
    if (written != size) {
        return false;
    }
    std::memcpy(state.lastTx, frame, size - 1);
    state.lastTx[size - 1] = '\0';
    return true;
}

bool isCurrent(Peer peer)
{
    return peer.link == Link::ble ? isBlePeerCurrent(peer.session)
                                  : isTcpPeerCurrent(peer.session);
}

template<class... Args>
void respond(Peer peer, const char* format, Args... args)
{
    if (!isCurrent(peer)) {
        return;
    }
    Reply reply{};
    const int size = std::snprintf(reply.data, sizeof(reply.data), format, args...);
    if (size < 0 || static_cast<std::size_t>(size) >= sizeof(reply.data)) {
        return;
    }
    reply.size = static_cast<std::size_t>(size);
    if (peer.link == Link::ble) {
        sendBleReply(peer.session, reply);
    } else {
        sendTcpReply(peer.session, reply);
    }
}

void bridgeTask(void*)
{
    Request pending{};
    bool awaitingReply = false;
    TickType_t sentAt = 0;
    uint32_t transaction = esp_random();
    LineBuffer uartLines;
    char uartBytes[128];
    DashboardState state{};
    TickType_t lastTelemetry = 0;

    for (;;) {
        const int count = uart_read_bytes(stmPort, uartBytes, sizeof(uartBytes), 0);
        if (count > 0) {
            state.rxBytes += count;
            uartLines.feed(uartBytes, count, [&](std::string_view line) {
                chassis::Telemetry telemetry;
                if (chassis::parseTelemetry(line, telemetry)) {
                    state.telemetry = telemetry;
                    state.online = true;
                    lastTelemetry = xTaskGetTickCount();
                } else {
                    uint32_t id = 0;
                    if (!parseStm32Pong(line, id)) {
                        return;
                    }
                    if (awaitingReply && id == transaction
                        && xTaskGetTickCount() - sentAt < replyTimeout) {
                        respond(pending.peer, "PONG,%" PRIu32 ",STM\n", pending.ping.id);
                        awaitingReply = false;
                    }
                }
                std::memcpy(state.lastRx, line.data(), line.size());
                state.lastRx[line.size()] = '\0';
            });
        }

        const TickType_t now = xTaskGetTickCount();
        state.online = state.online && now - lastTelemetry < pdMS_TO_TICKS(700);
        TimedJog motion{};
        if (xQueueReceive(jogs, &motion, 0) == pdTRUE) {
            if (motion.jog.direction == 'S'
                || (state.online && now - motion.received < pdMS_TO_TICKS(120))) {
                char frame[16];
                const int size = std::snprintf(frame, sizeof(frame), "J,%c,%d\n",
                                               motion.jog.direction, motion.jog.duty);
                sendFrame(state, frame, size);
            }
        }
        xQueueOverwrite(dashboardStates, &state);

        if (awaitingReply && !isCurrent(pending.peer)) {
            awaitingReply = false;
        }
        if (awaitingReply && xTaskGetTickCount() - sentAt >= replyTimeout) {
            respond(pending.peer, "ERR,%" PRIu32 ",TIMEOUT\n", pending.ping.id);
            awaitingReply = false;
        }

        Request request{};
        if (xQueueReceive(requests, &request, pdMS_TO_TICKS(10)) != pdTRUE
            || !isCurrent(request.peer)) {
            continue;
        }
        if (!request.valid) {
            respond(request.peer, "ERR,BAD_FRAME\n");
        } else if (request.ping.local) {
            respond(request.peer, "PONG,%" PRIu32 ",ESP\n", request.ping.id);
        } else if (awaitingReply) {
            respond(request.peer, "ERR,%" PRIu32 ",BUSY\n", request.ping.id);
        } else {
            // Give each UART request its own ID so a late reply cannot satisfy a new request.
            char frame[24];
            const int size = std::snprintf(frame, sizeof(frame), "PING,%" PRIu32 "\n", ++transaction);
            if (sendFrame(state, frame, size)) {
                pending = request;
                sentAt = xTaskGetTickCount();
                awaitingReply = true;
            } else {
                respond(request.peer, "ERR,%" PRIu32 ",UART\n", request.ping.id);
            }
        }
    }
}

} // namespace

void startBridge()
{
    uart_config_t config{};
    config.baud_rate = 115200;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;

    ESP_ERROR_CHECK(uart_param_config(stmPort, &config));
    ESP_ERROR_CHECK(uart_set_pin(stmPort, 21, 20,
                                UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(stmPort, 512, 0, 0, nullptr, 0));
    requests = xQueueCreate(12, sizeof(Request));
    jogs = xQueueCreate(1, sizeof(TimedJog));
    dashboardStates = xQueueCreate(1, sizeof(DashboardState));
    ESP_ERROR_CHECK(requests && jogs && dashboardStates ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreate(bridgeTask, "stm32_bridge", 4096, nullptr, 5, nullptr)
                    == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}

bool submitLine(Peer peer, std::string_view line)
{
    Request request{};
    request.peer = peer;
    request.valid = parsePing(line, request.ping);
    return xQueueSend(requests, &request, 0) == pdTRUE;
}

DashboardState dashboardState()
{
    DashboardState state{};
    xQueuePeek(dashboardStates, &state, 0);
    return state;
}

void submitJog(chassis::Jog jog)
{
    const TimedJog motion{jog, xTaskGetTickCount()};
    xQueueOverwrite(jogs, &motion);
}

} // namespace wireless
