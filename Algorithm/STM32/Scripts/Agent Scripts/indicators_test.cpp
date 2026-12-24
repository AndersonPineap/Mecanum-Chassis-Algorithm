#include "indicators.hpp"
#include "model/check.hpp"
using namespace DriverBoard;

int main(){
    Indicators led;
    for(unsigned t=0;t<12500;++t) {
        led.update(t+500);
        CHECK(led.beeping==(t<60 || (t>=105 && t<165) ||
                            (t>=225 && t<325) || (t>=400 && t<620)));
        CHECK(led.grb>=0x020000 && led.grb<=0x1e0000 && !(led.grb&0xffff));
    }
    led.update(500); // elapsed clock wraps without a new boot
    CHECK(!led.beeping);
    CHECK(Indicators::breathe(1200)>Indicators::breathe(600));
    CHECK(Indicators::breathe(0)==Indicators::breathe(2400));

    Indicators spin;
    spin.update(1000,true);
    CHECK(spin.spinning && spin.beeping && spin.grb==0x0000ff00u);
    spin.update(1200,true);
    CHECK(spin.beeping && spin.grb==0);
    spin.update(1400,true);
    CHECK(spin.beeping && spin.grb==0x0000ff00u);
    spin.update(5999,true);
    CHECK(spin.beeping);
    spin.update(6000,true);
    CHECK(!spin.beeping);
    spin.update(6100,false);
    CHECK(!spin.spinning && !spin.beeping && spin.grb==Indicators::breathe(5100));
}
