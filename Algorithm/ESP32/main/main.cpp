#include "race.hpp"
#include <cstdio>
#include "lwip/sockets.h"
#include <atomic>
#include "bootloader_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/uart.h"
#include "esp_event.h"
#include "esp_attr.h"

#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs_flash.h"


namespace {
constexpr uart_port_t port = UART_NUM_1; // H13, separate from USB Serial/JTAG

uint32_t ms() { return uint32_t(esp_timer_get_time()/1000); }


std::atomic<bool> lost{false};
void stationLeft(void*,esp_event_base_t,int32_t,void*) { lost=true; }
constexpr char apSsid[]="KumoriCar";
constexpr char apPassword[]="Kumori123";
static_assert(sizeof(apPassword)-1>=8 && sizeof(apPassword)-1<=63,"WPA2 needs 8-63 characters");

void setupRadio() {
    ESP_ERROR_CHECK(nvs_flash_init()); // no automatic wipe on failure
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    if(!esp_netif_create_default_wifi_ap()) abort();
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_AP_STADISCONNECTED,stationLeft,nullptr));
    wifi_config_t cfg{};
    std::memcpy(cfg.ap.ssid,apSsid,std::strlen(apSsid));
    cfg.ap.ssid_len=std::strlen(apSsid);
    std::memcpy(cfg.ap.password,apPassword,std::strlen(apPassword));
    cfg.ap.authmode=WIFI_AUTH_WPA2_PSK;
    cfg.ap.channel=PCB3_CHANNEL;
    cfg.ap.max_connection=1;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP,&cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    std::printf("AP %s  UDP 192.168.4.1:4073\n",apSsid);
}
}
extern "C" void IRAM_ATTR __wrap_esp_cpu_wait_for_intr() {
    __asm__ volatile("nop" ::: "memory");
}

extern "C" void app_main() {
    uart_config_t config{};
    config.baud_rate=115200;
    config.data_bits=UART_DATA_8_BITS;
    config.parity=UART_PARITY_DISABLE;
    config.stop_bits=UART_STOP_BITS_1;
    config.flow_ctrl=UART_HW_FLOWCTRL_DISABLE;
    config.source_clk=UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_param_config(port,&config));
    ESP_ERROR_CHECK(uart_set_pin(port,21,20,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE));
    QueueHandle_t events=nullptr;
    ESP_ERROR_CHECK(uart_driver_install(port,2048,0,32,&events,0));

    setupRadio();
    ESP_ERROR_CHECK(uart_flush_input(port));
    int fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    sockaddr_in local{};
    local.sin_family=AF_INET;
    local.sin_port=htons(4073);
    if(fd<0 || bind(fd,reinterpret_cast<sockaddr*>(&local),sizeof local)
       || fcntl(fd,F_SETFL,O_NONBLOCK)<0) abort();
    race::Route route{};
    uint8_t serial[race::size]{}, data[128];
    size_t used=0;
    bool findingDelimiter=false;
    unsigned uartErrors=0;
    uint8_t queued[race::size]{};
    int queuedOp=-1;
    uint32_t queuedAt=0;
    for(;;) {
        uart_event_t ev{};
        if(lost.exchange(false)) {
            route={};
            queuedOp=-1;
            uartErrors=0;
            used=0;
            findingDelimiter=false;
            ESP_ERROR_CHECK(uart_flush_input(port));
        }
        while(xQueueReceive(events,&ev,0)) {
            if(ev.type==UART_DATA) continue;
            used=0;
            findingDelimiter=true;
            ESP_ERROR_CHECK(uart_flush_input(port));
            if(++uartErrors>=8) { route={}; queuedOp=-1; uartErrors=0; }
        }
        race::Frame frame{};
        sockaddr_in client{};
        socklen_t len=sizeof client;
        int n=recvfrom(fd,data,sizeof data,0,reinterpret_cast<sockaddr*>(&client),&len);
        const uint32_t previousSid=route.sid;
        if(n>0 && frame.decode(data,n,false)
           && (ntohl(client.sin_addr.s_addr)&0xffffff00)==0xc0a80400
           && route.accept(frame,client.sin_addr.s_addr,client.sin_port,ms())) {
            if(previousSid!=route.sid) queuedOp=-1;
            const auto op=frame.raw[1];
            // Keep at most one command. STOP can always replace it; INPUT can refresh INPUT.
            if(op==5 || queuedOp<0 || (queuedOp==7 && op==7)) {
                std::memcpy(queued,data,race::size);
                queuedOp=op;
                queuedAt=ms();
            }
        }
        if(queuedOp>=0) {
            if(!route.live(ms()) || ms()-queuedAt>=100) queuedOp=-1;
            else if(queuedOp==5 || uart_wait_tx_done(port,0)==ESP_OK) {
                // Authorization and expiry are checked at the controller.
                (void)uart_write_bytes(port,queued,sizeof queued);
                queuedOp=-1;
            }
        }
        n=uart_read_bytes(port,data,sizeof data,0);
        for(int i=0;i<n;i++) {
            if(findingDelimiter) {
                if(!data[i]) findingDelimiter=false;
                continue;
            }
            if(used<race::size) serial[used++]=data[i];
            if(data[i]) continue;
            if(route.live(ms()) && frame.decode(serial,used,true)
               && frame.session()==route.sid && !lost.load()) {
                uartErrors=0;
                sockaddr_in out{};
                out.sin_family=AF_INET;
                out.sin_addr.s_addr=route.ip;
                out.sin_port=route.port;
                sendto(fd,serial,used,0,reinterpret_cast<sockaddr*>(&out),sizeof out);
            }
            used=0;
        }
        vTaskDelay(1);
    }
}

