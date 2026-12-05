#ifndef BUCK_PATTERN_H
#define BUCK_PATTERN_H
#include <stdint.h>
#include "bench_config.h"

enum { BUCK_PRECHARGE=1,BUCK_RAMP=2,BUCK_CLOSED=4 };
typedef struct {uint32_t stage,ticks,duty;} BuckPattern;
enum { BUCK_LIGHT_NORMAL=0,BUCK_LIGHT_PULSE=1,BUCK_LIGHT_SKIP=2 };
/* Thresholds and feedback must use the same units. Firmware uses ADC codes,
 * while the plant model uses millivolts and milliamps. */
typedef struct {
 uint16_t handoff,enter_current,exit_current,exit_voltage,skip_high,skip_low;
} BuckLightLimits;
typedef struct {
 uint16_t arm_current,drop_current,arm_voltage,drop_voltage;
} BuckShapeLimits;
void Buck_Reset(volatile BuckPattern *pattern);
void Buck_Tick(volatile BuckPattern *pattern);
/* Small hot-path helpers: inline at the caller to avoid ARMCC call/return
 * and register spill overhead in the 150 kHz IRQ. */
static inline uint32_t Buck_InputCompare(uint32_t duty)
{
 return duty?BUCK_PERIOD*duty/1000U+BUCK_DEAD_PWM_COUNTS:0U;
}
static inline uint32_t Buck_CanPublish(uint32_t phase,uint32_t cycles)
{
 return phase<BUCK_PERIOD && cycles<=BENCH_PWM_BUDGET_CYCLES &&
        phase+cycles*BUCK_TICKS_PER_CPU_CYCLE<=BUCK_PERIOD-BENCH_PUBLISH_MARGIN;
}
uint32_t Buck_UpdateLight(volatile BuckPattern *pattern,uint32_t mode,
                         uint16_t vout,uint16_t iout,const BuckLightLimits *limits);
/* Apply a smaller Q1 pulse in the refresh slot only at a sufficiently
 * loaded, settled synchronous operating point. */
static inline uint32_t Buck_UpdateRefreshLimit(uint32_t limit,uint16_t vout,
                                               uint16_t iout,const BuckShapeLimits *thresholds)
{
 if(limit==BUCK_SHAPED_REFRESH_COMPARE){
  if(iout<thresholds->drop_current || vout<thresholds->drop_voltage)
   return BUCK_REFRESH_MAX_COMPARE;
  return limit;
 }
 if(iout>=thresholds->arm_current && vout>=thresholds->arm_voltage)
  return BUCK_SHAPED_REFRESH_COMPARE;
 return BUCK_REFRESH_MAX_COMPARE;
}

/* The trigger is the B rollover that loaded the current compare. The
 * shadow written here is loaded at the following rollover. B is sampled
 * just before A, within half a B period after allowance for phase skew. */
static inline uint32_t Buck_NextSlotIsRefresh(uint32_t phase_a,uint32_t phase_b)
{
 const int32_t a_at_b_rollover=(int32_t)phase_a-(int32_t)phase_b;
 const int32_t lead=(int32_t)((BUCK_INPUTS_PER_REFRESH-2U)*BUCK_PERIOD);
 const int32_t half=(int32_t)(BUCK_PERIOD/2U);
 return a_at_b_rollover>=lead-half && a_at_b_rollover<lead+half;
}
/* Only change Q4 output ownership in Timer A's first regular slot. The
 * next B slot is also regular; there is a complete subsequent B ISR in
 * which to publish the capped compare for the first possible Q4 pulse. */
static inline uint32_t Buck_RefreshArmWindow(uint32_t phase_a)
{
 return phase_a<BUCK_PERIOD-BUCK_ALIGNMENT_MARGIN;
}

typedef struct { uint16_t settled_ms,permille; } BuckRedistribution;
static inline uint32_t Buck_RedistributionStep(BuckRedistribution *state,uint32_t enabled,uint32_t near_target)
{
 if(!enabled){state->settled_ms=state->permille=0U;}
 else if(near_target){
  if(state->settled_ms<BUCK_REDIST_HOLD_MS)++state->settled_ms;
  else if(state->permille<BUCK_REDIST_MAX_PERMILLE)++state->permille;
 }else if(!state->permille)state->settled_ms=0U;
 return BUCK_PERIOD*(uint32_t)state->permille/1000U;
}

/* Next B slot from the same bounded A/B snapshot used by v10. Slot 0 is
 * the first normal slot; 1 the second; 2 contains Q4 refresh. */
static inline uint32_t Buck_NextSlot(uint32_t phase_a,uint32_t phase_b)
{
 int32_t phase=(int32_t)phase_a-(int32_t)phase_b;
 const int32_t half=(int32_t)(BUCK_PERIOD/2U);
 /* A may wrap slightly before B during the last input slot. Unwrap that
  * signed phase before classifying the next first slot. */
 if(phase< -half)phase+=(int32_t)BUCK_REFRESH_PERIOD;
 if(phase>=half && phase<(int32_t)BUCK_PERIOD+half)return 2U;
 if(phase>=(int32_t)BUCK_PERIOD+half && phase<(int32_t)(2U*BUCK_PERIOD)+half)return 0U;
 return 1U;
}
static inline uint32_t Buck_CompareForSlot(uint32_t slot,uint32_t compare,uint32_t limit,uint32_t shift)
{
 if(slot==2U){
  if(compare>limit)compare=limit;
  return compare>shift?compare-shift:0U;
 }
 if(slot==0U){
  compare+=shift;
  if(compare>BUCK_MAX_COMPARE)compare=BUCK_MAX_COMPARE;
 }
 return compare;
}
#endif
