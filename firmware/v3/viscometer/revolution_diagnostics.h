#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace RevolutionDiagnostics {
struct Summary {
  double mean=NAN;
  double span=NAN;
  unsigned turns=0;
};

// The input position is cumulative emitted STEP pulses when available.
// Pulse counts describe commanded rotation and cannot detect missed motor steps.
class Accumulator {
 public:
  Accumulator(uint32_t pulsesPerTurn,uint32_t maxGap)
    : period(pulsesPerTurn),gapLimit(maxGap) {}

  void sample(uint64_t pulse,double adc){
    if(!period||!std::isfinite(adc))return;
    if(!started){
      started=true;
      previous=pulse;
      value=minimum=maximum=adc;
      boundary=pulse+period;
      return;
    }
    if(pulse<=previous)return;
    minimum=std::min(minimum,adc);
    maximum=std::max(maximum,adc);
    const uint64_t gap=pulse-previous;
    if(gap>gapLimit){
      // Drop the interrupted turn and restart at the next original boundary.
      if(pulse>=boundary)boundary+=((pulse-boundary)/period+1)*period;
      valid=false;
      area=0;
    }else{
      uint64_t from=previous;
      double left=value;
      while(from<pulse){
        const uint64_t to=std::min(pulse,boundary);
        const double right=value+(adc-value)*double(to-previous)/double(gap);
        if(valid)area+=(left+right)*0.5*double(to-from);
        if(to==boundary){
          if(valid){total+=area;++turns;}
          boundary+=period;
          valid=true;
          area=0;
        }
        left=right;
        from=to;
      }
    }
    previous=pulse;
    value=adc;
  }

  Summary summary() const {
    return {turns?total/(double(turns)*period):NAN,
            started?maximum-minimum:NAN,turns};
  }

 private:
  uint32_t period,gapLimit;
  uint64_t previous=0,boundary=0;
  double value=0,minimum=0,maximum=0,area=0,total=0;
  unsigned turns=0;
  bool started=false,valid=true;
};

inline double zeroShift(double before,double after){return after-before;}
}
