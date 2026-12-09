#include "viscometer/motion_core.h"
#include "viscometer/ota_first_boot.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>

static int risingEdges(StepClock& clock, unsigned tickLimit) {
  int steps=0;
  for (unsigned i=0;i<tickLimit;++i) if (clock.tick(40000)>0) ++steps;
  return steps;
}

int main() {
  assert(otaFirstBootDecision(999,true,true,true)==OtaFirstBoot::Wait);
  assert(otaFirstBootDecision(1000,true,true,true)==OtaFirstBoot::Confirm);
  assert(otaFirstBootDecision(10000,true,false,true)==OtaFirstBoot::Wait);
  assert(otaFirstBootDecision(12000,true,true,true)==OtaFirstBoot::Confirm);
  assert(otaFirstBootDecision(19999,true,true,true)==OtaFirstBoot::Confirm);
  assert(otaFirstBootDecision(19999,false,true,true)==OtaFirstBoot::Wait);
  assert(otaFirstBootDecision(19999,true,false,true)==OtaFirstBoot::Wait);
  assert(otaFirstBootDecision(19999,true,true,false)==OtaFirstBoot::Wait);
  assert(otaFirstBootDecision(20000,true,true,true)==OtaFirstBoot::Rollback);
  assert(otaFirstBootDecision(20000,false,false,false)==OtaFirstBoot::Rollback);
  std::puts("OTA first boot confirmation and timeout passed");
  assert(finiteJogFits(-1,100,120,100,250));
  assert(finiteJogFits(1,150,1,100,250));
  assert(!finiteJogFits(-1,101,120,100,250));
  assert(!finiteJogFits(1,151,120,100,250));
  assert(!finiteJogFits(1,10,121,100,250));
  assert(!finiteJogFits(1,10,NAN,100,250));
  assert(!finiteJogFits(0,10,100,100,250));
  assert(!finiteJogFits(1,0,100,100,250));
  assert(!finiteJogFits(1,10,100,-1,250));

  const ZReferences unset{};
  assert(setupJogFits(-1,10,37.5f,0,unset,320000));
  assert(setupJogFits(1,1000,37.5f,0,unset,320000));
  assert(!setupJogFits(1,1001,37.5f,0,unset,320000));
  assert(!setupJogFits(1,10,38.0f,0,unset,320000));
  assert(!setupJogFits(1,10,NAN,0,unset,320000));
  assert(!setupJogFits(1,10,1,319995,unset,320000));

  const auto downFirst=planSetDown(unset,-1200,320000);
  assert(downFirst.ok && !downFirst.next.upper && downFirst.next.lower && downFirst.next.lowerAt==-1200);
  assert(!setupJogFits(1,1,20,-1200,downFirst.next,320000));
  assert(setupJogFits(-1,10,20,-1200,downFirst.next,320000));
  assert(!setupJogFits(1,11,20,-1210,downFirst.next,320000));
  const auto invalidTop=planSetUp(downFirst.next,-1199,320000);
  assert(!invalidTop.ok && !invalidTop.next.upper && invalidTop.next.lowerAt==-1200);
  const auto tooLong=planSetUp(downFirst.next,-321201,320000);
  assert(!tooLong.ok && tooLong.next.lowerAt==-1200);
  const auto upperAt=planSetUp(downFirst.next,-2200,320000);
  assert(upperAt.ok && upperAt.next.upper && upperAt.next.lower && upperAt.next.lowerAt==1000);
  const auto newDown=planSetDown(upperAt.next,900,320000);
  assert(newDown.ok && newDown.next.upper && newDown.next.lowerAt==900);
  const auto newUp=planSetUp(newDown.next,100,320000);
  assert(newUp.ok && newUp.next.upper && newUp.next.lowerAt==800);
  const auto invalidDown=planSetDown(newDown.next,0,320000);
  assert(!invalidDown.ok && invalidDown.next.upper && invalidDown.next.lowerAt==900);
  const auto onlyTop=planSetUp(unset,100,320000);
  assert(onlyTop.ok && onlyTop.next.upper && !onlyTop.next.lower);
  assert(!setupJogFits(-1,1,20,0,onlyTop.next,320000));
  assert(setupJogFits(1,10,20,0,onlyTop.next,320000));

  FiniteJogTicket ticket;
  ticket.next=42;
  assert(ticket.matches(42,7,7));
  assert(!ticket.matches(42,7,0));
  assert(!ticket.matches(42,7,8));
  ticket.invalidate();
  assert(!ticket.matches(42,7,7));
  assert(!ticket.matches(42,8,8));
  assert(ticket.matches(43,8,8));
  ticket.next=UINT32_MAX;
  ticket.invalidate();
  assert(ticket.next==1);

  for (const int requested : {10,100,1000}) {
    StepClock clock;
    clock.reset(requested,12800,12000,true);
    assert(risingEdges(clock,12000)==requested);
    assert(clock.remaining==0 && !clock.expired);
    assert(risingEdges(clock,40000)==0);
  }
  StepClock stalled;
  stalled.reset(100,200,12000,true);
  assert(risingEdges(stalled,40000)==59);
  assert(stalled.expired);
  assert(risingEdges(stalled,40000)==0);
  std::puts("Finite jog limits, replay, disconnect generation and pulse budget passed");
}
