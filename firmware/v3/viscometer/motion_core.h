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

constexpr float FINITE_JOG_MAX_RPM = 120.0f;

inline bool finiteJogFits(int direction, int32_t steps, float rpm, int32_t position, int32_t height) {
  if ((direction != -1 && direction != 1) || steps <= 0 ||
      !(rpm >= 1 && rpm <= FINITE_JOG_MAX_RPM) || position < 0 || position > height) return false;
  return steps <= (direction < 0 ? position : height - position);
}

constexpr int32_t SETUP_JOG_MAX_STEPS = 1000;
constexpr float SETUP_JOG_MAX_RPM = 37.5f;

// Upper is always the zero of the current frame. The lower reference can be
// marked first in the current boot's frame, then translated when upper is set.
struct ZReferences { bool upper=false,lower=false; int32_t lowerAt=0; };
struct ZReferenceEdit { bool ok; ZReferences next; };

constexpr ZReferenceEdit planSetUp(ZReferences refs, int32_t at, int32_t maxTravel) {
  if (!refs.lower) return {true,{true,false,0}};
  const int64_t span = int64_t(refs.lowerAt) - at;
  if (span <= 0 || span > maxTravel) return {false,refs};
  return {true,{true,true,int32_t(span)}};
}
constexpr ZReferenceEdit planSetDown(ZReferences refs, int32_t at, int32_t maxTravel) {
  if (at < -maxTravel || at > maxTravel || (refs.upper && at <= 0)) return {false,refs};
  return {true,{refs.upper,true,at}};
}
constexpr bool setupJogFits(int direction, int32_t steps, float rpm, int32_t position,
                            ZReferences refs, int32_t maxTravel) {
  if ((direction != -1 && direction != 1) || steps < 1 || steps > SETUP_JOG_MAX_STEPS ||
      !(rpm >= 1 && rpm <= SETUP_JOG_MAX_RPM)) return false;
  const int32_t low = refs.upper ? 0 : -maxTravel;
  const int32_t high = refs.lower ? refs.lowerAt : maxTravel;
  const int64_t target = int64_t(position) + int64_t(direction) * steps;
  return position >= low && position <= high && target >= low && target <= high;
}

struct FiniteJogTicket {
  uint32_t next = 1;
  bool matches(uint32_t ticket, uint32_t requestLink, uint32_t activeLink) const {
    return ticket == next && requestLink != 0 && requestLink == activeLink;
  }
  void invalidate() {
    if (++next == 0) next = 1;
  }
};
