#include "viscometer/motion_core.h"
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
  assert(finiteJogFits(-1,100,120,100,250));
  assert(finiteJogFits(1,150,1,100,250));
  assert(!finiteJogFits(-1,101,120,100,250));
  assert(!finiteJogFits(1,151,120,100,250));
  assert(!finiteJogFits(1,10,121,100,250));
  assert(!finiteJogFits(1,10,NAN,100,250));
  assert(!finiteJogFits(0,10,100,100,250));
  assert(!finiteJogFits(1,0,100,100,250));
  assert(!finiteJogFits(1,10,100,-1,250));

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
