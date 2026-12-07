#pragma once
#include <stdint.h>
// Pure integer phase accumulator, shared by hardware ISR and host tests.
// A high pulse always lasts one tick; no two rising edges can be adjacent.
struct StepClock {
  uint32_t phase=0, rate=0, lease=0;
  int32_t remaining=0; bool high=false, expired=false, leased=false;
  void reset(int32_t steps,uint32_t initialRate,uint32_t ticks,bool withLease){phase=0;rate=initialRate;remaining=steps;high=false;expired=false;lease=ticks;leased=withLease;}
  // return +1 rising edge, -1 falling edge, 0 unchanged. Lease ticks independent of HTTP/main loop.
  __attribute__((always_inline)) inline int tick(uint32_t tickHz){
    if(leased&&remaining>0){if(lease>0)--lease;if(lease==0){remaining=0;expired=true;}}
    if(remaining<=0){if(high){high=false;return -1;}return 0;}
    phase+=rate;
    if(high){high=false;return -1;}
    if(phase>=tickHz){phase-=tickHz;--remaining;high=true;return 1;}
    return 0;
  }
};
