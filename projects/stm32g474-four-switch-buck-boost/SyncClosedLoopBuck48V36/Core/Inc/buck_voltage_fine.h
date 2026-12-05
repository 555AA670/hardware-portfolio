#ifndef BUCK_VOLTAGE_FINE_H
#define BUCK_VOLTAGE_FINE_H
#include <stdint.h>
#include "bench_config.h"

/* High-resolution 1 ms synchronous voltage-loop candidate. All math stays
 * in the main control tick. The PWM IRQ receives a precomputed CMP. */
#ifndef FINE_KP_PERMILLE_PER_V
#define FINE_KP_PERMILLE_PER_V 12
#endif
#ifndef FINE_KI_CENTI_PERMILLE_PER_V_MS
#define FINE_KI_CENTI_PERMILLE_PER_V_MS 80
#endif
#define FINE_Q 65536L
typedef struct {int32_t integral_q16;uint32_t filtered_mv,duty_q16;} BuckVoltageFine;
static inline int32_t FineBound(int64_t n)
{
 const int32_t hi=(int32_t)BUCK_MAX_PERMILLE*FINE_Q;
 return n<0?0:n>hi?hi:(int32_t)n;
}
static inline int32_t FineP(int32_t error)
{
 return (int32_t)((int64_t)error*FINE_KP_PERMILLE_PER_V*FINE_Q/1000);
}
static inline void BuckFineTrack(BuckVoltageFine *c,uint32_t duty,uint32_t vout_mv)
{
 c->duty_q16=duty*FINE_Q;c->filtered_mv=vout_mv;
 c->integral_q16=FineBound((int64_t)c->duty_q16-FineP((int32_t)BENCH_TARGET_MV-(int32_t)vout_mv));
}
static inline uint32_t BuckFineUpdate(BuckVoltageFine *c,uint32_t vout_mv)
{
 const int32_t max=(int32_t)BUCK_MAX_PERMILLE*FINE_Q;
 c->filtered_mv=(7U*c->filtered_mv+vout_mv+4U)/8U;
 const int32_t err=(int32_t)BENCH_TARGET_MV-(int32_t)c->filtered_mv;
 const int32_t p=FineP(err),old=(int32_t)c->duty_q16;
 const int32_t trial=FineBound((int64_t)c->integral_q16+(int64_t)err*FINE_KI_CENTI_PERMILLE_PER_V_MS*FINE_Q/100000);
 int32_t req=trial+p;
 /* Keep the proven absolute duty and asymmetric slew, with conditional
  * integration on both rails and while limited by slew. */
 if(!((err>0&&(req>max||req>old+FINE_Q)) ||
      (err<0&&(req<0||req<old-4*FINE_Q))))c->integral_q16=trial;
 req=FineBound((int64_t)c->integral_q16+p);
 int32_t delta=req-old;
 if(delta>FINE_Q)delta=FINE_Q;
 if(delta< -4*FINE_Q)delta= -4*FINE_Q;
 c->duty_q16=(uint32_t)(old+delta);
 return c->duty_q16;
}
static inline uint32_t BuckFineCompare(uint32_t duty_q16)
{
 if(!duty_q16)return 0;
 uint32_t cmp=(uint32_t)(((uint64_t)BUCK_PERIOD*duty_q16+500ULL*FINE_Q)/(1000ULL*FINE_Q))+BUCK_DEAD_PWM_COUNTS;
 return cmp>BUCK_MAX_COMPARE?BUCK_MAX_COMPARE:cmp;
}
static inline uint32_t BuckFinePermille(uint32_t duty_q16)
{
 return (duty_q16+FINE_Q/2)/FINE_Q;
}
#endif
