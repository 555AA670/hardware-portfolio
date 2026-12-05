#ifndef BOOST_VOLTAGE_H
#define BOOST_VOLTAGE_H
#include <stdint.h>
#include "bench_config.h"
/* Called at most once per millisecond, never from the 200 kHz PWM ISR. */
typedef struct { int32_t integral_q10; uint32_t filtered_mv, duty; } BoostVoltage;
static int32_t BoostVoltage_Proportional(int32_t error)
{
 return error*5/1000; /* 5 permille per volt */
}
static int32_t BoostVoltage_BoundIntegral(int32_t integral)
{
 const int32_t max=(int32_t)BOOST_OUTPUT_MAX_PERMILLE*1024;
 if(integral<0)return 0;
 return integral>max?max:integral;
}
static void BoostVoltage_Track(BoostVoltage *c,uint32_t duty,uint32_t vout_mv)
{
 c->duty=duty;
 c->filtered_mv=vout_mv;
 c->integral_q10=BoostVoltage_BoundIntegral(
  ((int32_t)duty-BoostVoltage_Proportional((int32_t)BENCH_TARGET_MV-(int32_t)c->filtered_mv))*1024);
}
static uint32_t BoostVoltage_Update(BoostVoltage *c,uint32_t vout_mv)
{
 int32_t err,p,request,delta,trial;
 const int32_t max=(int32_t)BOOST_OUTPUT_MAX_PERMILLE;
 const int32_t min=(int32_t)BOOST_OUTPUT_SYNC_MIN_PERMILLE;
 if(!c->filtered_mv)c->filtered_mv=vout_mv;
 else c->filtered_mv=(7U*c->filtered_mv+vout_mv+4U)/8U;
 err=(int32_t)BENCH_TARGET_MV-(int32_t)c->filtered_mv;
 p=BoostVoltage_Proportional(err);
 trial=BoostVoltage_BoundIntegral(c->integral_q10+err*1024/50000); /* 0.02 permille/V/ms */
 request=trial/1024+p;
 /* Conditional integration: do not wind up against a duty or slew limit. */
 if(!((err>0 && (request>max || request>(int32_t)c->duty+1)) ||
      (err<0 && (request<min || request<(int32_t)c->duty-4))))
  c->integral_q10=trial;
 request=c->integral_q10/1024+p;
 if(request<min)request=min;
 if(request>max)request=max;
 delta=request-(int32_t)c->duty;
 if(delta>1)delta=1;
 if(delta< -4)delta= -4;
 c->duty=(uint32_t)((int32_t)c->duty+delta);
 return c->duty;
}
#endif
