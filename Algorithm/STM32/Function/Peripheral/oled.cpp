#include "panel_internal.hpp"

namespace DriverBoard::panel_impl {
uint8_t pixels[8][128];

void row(int y,const char* text) {
    static const uint8_t font[][5]={
        {62,81,73,69,62},{0,66,127,64,0},{98,81,73,73,70},{34,65,73,73,54},
        {24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},
        {54,73,73,73,54},{6,73,73,41,30},
        {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},
        {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
        {0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
        {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
        {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
        {63,64,64,64,63},{31,32,64,32,31},{63,64,56,64,63},{99,20,8,20,99},
        {7,8,112,8,7},{97,81,73,69,67},{8,8,8,8,8},{0,0,0,0,0},
        // Lowercase glyphs in DriverBoard: r i v e o a d
        {124,8,4,4,8},{0,68,125,64,0},{28,32,64,32,28},{56,84,84,84,24},
        {56,68,68,68,56},{32,84,84,84,120},{56,68,68,72,127}
    };
    for(unsigned x=0;*text && x<21;++x) {
        char ch=*text++;
        if(ch=='.') { pixels[y][x*6+2]=pixels[y][x*6+3]=96; continue; }
        int index=ch>='0'&&ch<='9'?ch-'0':ch>='A'&&ch<='Z'?ch-'A'+10:ch=='-'?36:37;
        constexpr char lower[]="riveoad";
        for(unsigned i=0;i<sizeof(lower)-1;++i) if(ch==lower[i]) index=38+i;
        for(unsigned n=0;n<5;++n) pixels[y][x*6+n]=font[index][n];
    }
}
void compose(const Controller& c,unsigned page) {
    for(auto& r:pixels) for(auto& v:r) v=0;
    char buf[32];
    const uint32_t now=ms;
    std::snprintf(buf,sizeof buf,"DriverBoard RAC HSI %u",page+1);
    row(0,buf);
    if(page==0) {
        if(c.route.plan.id) {
            constexpr const char* labels[]={"","FORWARD","COAST","RIGHT","SETTLE","DONE","ABORT"};
            std::snprintf(buf,sizeof buf,"%s %u MM",labels[unsigned(c.route.phase)],unsigned(c.route.progress()));
            row(1,buf);
        } else {
            row(1,c.faults?"FAULT":c.busy()?"TEST":c.spinActive?"SPIN":c.unlocked?"UNLOCKED":"LOCKED");
        }
        row(2,c.owner==1?"OWNER WIFI":c.owner==2?"OWNER HC05":"OWNER NONE");
        std::snprintf(buf,sizeof buf,"STBY %u  HC05 %s",unsigned(stby()),bluetooth()?"UP":"DOWN");
        row(3,buf);
        row(4,!c.keyed?"NO KEY":c.configured?"CONFIG OK":"CONFIG PENDING");
        std::snprintf(buf,sizeof buf,"RACE %3u S  ULTIMATE",c.raceSeconds(now));
        row(5,buf);
        row(6,c.outputsApproved?"OUTPUTS APPROVED":"OUTPUTS INHIBITED");
    } else if(page==1) {
        const char* names[]={"LF","RF","LB","RB"};
        row(1,"WHEEL    PWM    RPM");
        for(unsigned i=0;i<4;i++) {
            std::snprintf(buf,sizeof buf,"%s%c   %5d %6d",names[i],i==2 && c.tuning.singlePhaseLB?'B':' ',c.drive[i],c.rpm[i]);
            row(i+2,buf);
        }
        row(6,c.still>=stationaryMs?"WHEELS STILL":"CHECK MOTION");
    } else {
        const auto& imu=c.imu;
        const char* model=bus.id==0x70?"MPU6500 OK":"MPU6050 OK";
        row(1,imu.ready(now)?model:imu.failed(now)?"IMU FAULT":imu.fresh(now)?"KEEP STILL":"WAIT IMU");
        if(imu.ready(now)) {
            std::snprintf(buf,sizeof buf,"CW DPS X10 %6d",int(imu.rate()*10));
            row(2,buf);
            std::snprintf(buf,sizeof buf,"BIAS DPS X100 %5d",int(imu.bias()*100));
            row(3,buf);
        } else {
            std::snprintf(buf,sizeof buf,"CAL %3u OF %u",imu.progress(),ImuSensor::zeroSamples);
            row(2,buf);
        }
        std::snprintf(buf,sizeof buf,"AGE MS %lu",(unsigned long)(now-imu.stamp()));
        row(4,buf);
        std::snprintf(buf,sizeof buf,"RESET %08lX",(unsigned long)resetReason);
        row(5,buf);
        std::snprintf(buf,sizeof buf,"FIRST %08lX",(unsigned long)c.first);
        row(6,buf);
    }
    std::snprintf(buf,sizeof buf,"FAULT %08lX",(unsigned long)c.faults);
    row(7,buf);
}
void screen(const Controller& c,unsigned page,uint32_t now) {
    if(!freeBus() || now-bus.screenAt<(bus.screenReady?3u:1100u)) return;
    // At 100 kHz reserve enough time for the next gyro sample before queuing.
    if(now-bus.sensorAt+(bus.screenReady?3u:4u)>=bus.delay) return;
    bus.screenAt=bus.started=now;
    auto send=[](uint8_t* bytes,unsigned n) {
        bus.active=Job::Display;
        if(HAL_I2C_Master_Transmit_IT(&hi2c1,oled,bytes,n)!=HAL_OK) {
            bus.screenReady=false;
            bus.active=Job::Idle;
        }
    };
    if(!bus.screenReady) {
        static uint8_t init[]={0,0xae,0xd5,0x80,0xa8,63,0xd3,0,0x40,0x8d,0x14,0x20,0,
            0xa1,0xc8,0xda,0x12,0x81,0x70,0xd9,0xf1,0xdb,0x40,0xa4,0xa6,0xaf};
        send(init,sizeof init);
        bus.block=0;
    } else if(!bus.block) {
        compose(c,page);
        static uint8_t range[]={0,0x21,0,127,0x22,0,7};
        send(range,sizeof range);
        ++bus.block;
    } else {
        static uint8_t d[17]={0x40};
        unsigned b=bus.block-1;
        for(unsigned j=0;j<16;++j) d[j+1]=pixels[b/8][b%8*16+j];
        send(d,sizeof d);
        bus.block=(bus.block+1)%65;
    }
}
// One V6 GRB pixel on PA6. Start clear of the TIM7 tick. Leave PVD and
// TIM7 unmasked even during the short pulse train. Stop on a stalled DWT.
__attribute__((optimize("O2"))) void pixel(uint32_t color) {
    if(!(DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk) || TIM7->CNT>=900) return;
    const uint32_t prior=__get_BASEPRI();
    __set_BASEPRI_MAX(2u<<(8-__NVIC_PRIO_BITS));
    __ISB();
    for(uint32_t mask=1u<<23;mask;mask>>=1) {
        const uint32_t high=(color & mask)?116u:42u;
        unsigned bound=100;
        GPIOA->BSRR=RGB_Pin;
        uint32_t start=DWT->CYCCNT;
        while(DWT->CYCCNT-start<high && --bound) {}
        GPIOA->BSRR=uint32_t(RGB_Pin)<<16;
        if(!bound) break;
        start=DWT->CYCCNT;
        while(DWT->CYCCNT-start<117 && --bound) {}
        if(!bound) break;
    }
    __set_BASEPRI(prior);
    __ISB();
}
} // namespace DriverBoard::panel_impl

namespace DriverBoard {
void panel(const Controller& c,unsigned page) {
    static uint32_t ledAt;
    const uint32_t now=ms;
    indicators.update(now,c.spinActive,c.autoWarn);
    GPIOB->BSRR=indicators.beeping ? BEEP_Pin : uint32_t(BEEP_Pin)<<16;
    if(panel_impl::bus.active==panel_impl::Job::Idle && now-ledAt>=25 && TIM7->CNT<900) {
        ledAt=now;
        panel_impl::pixel(indicators.grb);
    }
    panel_impl::screen(c,page,now);
}
} // namespace DriverBoard
