#include "vehicle.hpp"
#include "drive.hpp"
#include <cassert>
using namespace DriverBoard;
int main(){
    auto t=vehicleTuning();
    assert(!vehicleApproved && !t.calibrated);
    for(int sign : {1,-1}){
        Frame out;
        assert(out.prepare({sign,sign,sign,sign},t.motorSign,1));
        assert(out.direction==(sign>0?0x99u:0x66u));
        Motion m;
        assert(!m.sample({-77*sign,106*sign,30,63*sign},20,20,0,t));
        for(int i : {0,1,3}) assert(m.rpm[i]*sign>0);
        assert(m.counter[2]==30);
    }
}
