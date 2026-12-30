// Test logica pura environment (3.5.9).
#include <cassert>
#include <cstring>
#include <iostream>
#include "../env_logic.h"
int main() {
  const int32_t invalidState=(int32_t)0x8007139Fu;
  const int32_t invalidArg=(int32_t)0x80070057u;
  assert(fbenv::IsLingeringProcessError(invalidState));
  assert(!fbenv::IsLingeringProcessError(invalidArg));
  assert(fbenv::IsInvalidArg(invalidArg));
  // Log reale: E_INVALIDARG immediato -> minime, poi nullptr, no retry uguali.
  auto d=fbenv::NextEnvAttempt(0,invalidArg,true,0.01,1);
  assert(d.mode==1 && d.delayMs<=100 && !d.giveUp);
  d=fbenv::NextEnvAttempt(1,invalidArg,true,0.02,2);
  assert(d.mode==2 && d.delayMs<=100);
  // Processo precedente vero: stesso modo con estensioni fino a 45 s.
  d=fbenv::NextEnvAttempt(0,invalidState,true,3,2); assert(d.mode==0);
  d=fbenv::NextEnvAttempt(1,invalidState,true,44,9); assert(d.mode==1);
  d=fbenv::NextEnvAttempt(0,invalidState,true,45,9); assert(d.mode==2);
  // Altri errori: retry breve stesso modo, poi degrada.
  d=fbenv::NextEnvAttempt(0,(int32_t)0x80004005u,true,1,1); assert(d.mode==0);
  d=fbenv::NextEnvAttempt(0,(int32_t)0x80004005u,true,9,5); assert(d.mode==1);
  d=fbenv::NextEnvAttempt(2,(int32_t)0x80004005u,true,9,31); assert(d.giveUp);
  assert(std::strstr(fbenv::EnvModeName(1),"minime"));
  std::cout<<"env_logic_test OK\n";
}
