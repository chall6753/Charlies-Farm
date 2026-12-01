#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace hydro {
struct FarmRules {
    uint16_t heatOn=180, heatOff=200, fanOff=240, fanOn=260;
    uint16_t humidityOff=650, humidityOn=750, lightOn=360, lightOff=1260;
    uint16_t ecLow=1300, phLow=550, phHigh=620;
    bool valid() const {
        return heatOn < heatOff && heatOff <= 500 && fanOff < fanOn && fanOn <= 500 &&
            humidityOff < humidityOn && humidityOn <= 1000 && lightOn < 1440 &&
            lightOff < 1440 && lightOn != lightOff && ecLow > 0 && ecLow <= 10000 &&
            phLow < phHigh && phHigh <= 1400;
    }
    bool lightsAt(uint16_t minute) const {
        return lightOn < lightOff ? minute >= lightOn && minute < lightOff :
            minute >= lightOn || minute < lightOff;
    }
    void encode(char (&wire)[45]) const {
        const uint16_t fields[]{heatOn,heatOff,fanOff,fanOn,humidityOff,humidityOn,lightOn,lightOff,ecLow,phLow,phHigh};
        for (unsigned i=0;i<11;++i) snprintf(wire+4*i,5,"%04x",unsigned(fields[i]));
    }
    bool decode(const char *wire) {
        if (strlen(wire)!=44) return false;
        FarmRules next;
        uint16_t *fields[]{&next.heatOn,&next.heatOff,&next.fanOff,&next.fanOn,&next.humidityOff,&next.humidityOn,&next.lightOn,&next.lightOff,&next.ecLow,&next.phLow,&next.phHigh};
        for (auto field : fields) {
            unsigned value=0;
            for(unsigned j=0;j<4;++j) {
                char c=*wire++;
                if(c>='0' && c<='9') value=value*16+c-'0';
                else if(c>='a' && c<='f') value=value*16+10+c-'a';
                else return false;
            }
            *field=value;
        }
        if(!next.valid()) return false;
        *this=next;
        return true;
    }
};
}
