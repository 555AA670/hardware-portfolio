#ifndef MIXED_POLICY_H
#define MIXED_POLICY_H
#include <stdint.h>
#include "bench_config.h"

/* Effective on-time command. A and B share a clock and period. Q4's
 * pulse deliberately lies INSIDE Q1's high window in steady mixed mode. */
static inline uint32_t Mix_Q4End(uint32_t d4_permille)
{return MIX_Q4_SET+BUCK_DEAD_PWM_COUNTS+(BUCK_PERIOD*d4_permille+500U)/1000U;}
static inline uint32_t Mix_Q1Compare(float duty)
{return duty<=0.0f?0U:(uint32_t)(BUCK_PERIOD*duty+0.5f)+BUCK_DEAD_PWM_COUNTS;}
static inline uint32_t Mix_Q4Compare(float duty)
{return MIX_Q4_SET+BUCK_DEAD_PWM_COUNTS+(uint32_t)(BUCK_PERIOD*duty+0.5f);}
static inline float Mix_Clamp(float x,float lo,float hi)
{return x<lo?lo:x>hi?hi:x;}
/* The original bias law up to x=15%, followed by a boost-side-only tail.
 * Preserve the input low-side bootstrap window instead of raising Q1. */
static inline float Mix_D1(float x)
{return Mix_Clamp(.73f+x,0.0f,.88f);}
static inline float Mix_Ff(float ref,float vin)
{
 float x=(ref-.73f*vin)/(vin+ref);
 return x>.15f?1.0f-.88f*vin/ref:x;
}
typedef struct {float x,integral,ref,track_loss;} MixedControl;
static inline void Mix_Track(MixedControl *c,float v,float vin,float start_duty)
{
 float ff=Mix_Ff(v,vin),x;
 /* The settled asynchronous duty is held for 10 ms before this call.
  * Infer mean transfer loss from measured volt-seconds, removing only the
  * estimated Q3 diode drop on the interval that will become synchronous.
  * This avoids a large negative volt-second jump with uncertain losses. */
 float async_hi=1.0f-MIX_ASYNC_D4*.001f;
 float drop=start_duty*vin-async_hi*v-
             .80f*(async_hi-2.0f*(float)BUCK_DEAD_PWM_COUNTS/BUCK_PERIOD);
 drop=Mix_Clamp(drop,0.0f,3.0f);c->track_loss=drop;
 x=(v+drop-.73f*vin)/(vin+v);
 if(x>.15f)x=1.0f-(.88f*vin-drop)/v;
 c->ref=v;
 c->x=Mix_Clamp(x,.10f,.18f);
 c->integral=c->x-ff;
}
static inline void Mix_Update(MixedControl *c,float v,float vin)
{
 float ff,e,xp,xnew;
 c->ref=Mix_Clamp(c->ref+.004f,0.0f,BENCH_TARGET_MV*.001f);
 ff=Mix_Ff(c->ref,vin);e=c->ref-v;
 xp=ff+.005f*e+c->integral;
 xnew=Mix_Clamp(xp,.10f,.18f);
 if(xnew==xp||(xnew==.18f&&e<0.0f)||(xnew==.10f&&e>0.0f))
  c->integral+=.00035f*e;
 c->x=Mix_Clamp(xnew,c->x-.001f,c->x+.001f);
}
static inline uint32_t Mix_ValidPair(uint32_t b,uint32_t a,uint32_t sync)
{
 if(b>(BUCK_PERIOD*MIX_D1_MAX+500U)/1000U+BUCK_DEAD_PWM_COUNTS||
    a<Mix_Q4End(MIX_D4_MIN)||a>Mix_Q4End(MIX_D4_MAX))return 0U;
 if(sync){
  uint32_t expected=BUCK_DEAD_PWM_COUNTS+
    (BUCK_PERIOD*MIX_BIAS+500U)/1000U+(a-MIX_Q4_SET-BUCK_DEAD_PWM_COUNTS);
  uint32_t ceiling=BUCK_DEAD_PWM_COUNTS+(BUCK_PERIOD*MIX_D1_MAX+500U)/1000U;
  if(expected>ceiling)expected=ceiling;
  if(b+1U<expected||b>expected+1U||
     b<BUCK_PERIOD*830U/1000U+BUCK_DEAD_PWM_COUNTS-2U ||
     a+BUCK_DEAD_PWM_COUNTS+MIX_PHASE_MARGIN>=b)return 0U;
 }
 return 1U;
}
#endif
