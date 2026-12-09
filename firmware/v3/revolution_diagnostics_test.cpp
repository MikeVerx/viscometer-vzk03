#include "viscometer/revolution_diagnostics.h"
#include <cassert>
#include <cmath>

using RevolutionDiagnostics::Accumulator;
constexpr double pi=3.14159265358979323846;

int main(){
  for(double phase : {0.13,1.7,5.23}){
    for(double level : {4500.0,1'200'000.0}){
      Accumulator a(1000,30);
      // Nonzero starting pulse, arbitrary wave phase, and a partial final turn.
      for(unsigned pulse=37;pulse<=4487;pulse+=10){
        a.sample(pulse,level+130*std::sin(phase+2*pi*pulse/1000));
      }
      const auto d=a.summary();
      assert(d.turns==4);
      assert(std::abs(d.mean-level)<1e-7);
      assert(d.span>259&&d.span<=260);
      assert(RevolutionDiagnostics::zeroShift(level,level+310)==310);
    }
  }

  Accumulator dropped(1000,30);
  for(unsigned pulse=0;pulse<=4000;pulse+=10){
    if(pulse>=1250&&pulse<=1600)continue;
    dropped.sample(pulse,3200+80*std::sin(2*pi*pulse/1000));
  }
  assert(dropped.summary().turns==3);
  assert(std::abs(dropped.summary().mean-3200)<1e-7);

  Accumulator interrupted(1000,30);
  for(unsigned pulse=0;pulse<=790;pulse+=10)interrupted.sample(pulse,3200);
  assert(interrupted.summary().turns==0);
  assert(std::isnan(interrupted.summary().mean));
}
