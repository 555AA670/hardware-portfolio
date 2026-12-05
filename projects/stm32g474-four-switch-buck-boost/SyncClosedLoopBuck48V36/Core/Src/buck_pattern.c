#include "buck_pattern.h"

void Buck_Reset(volatile BuckPattern *pattern)
{
 pattern->stage=BUCK_PRECHARGE;
 pattern->ticks=0;
 pattern->duty=0;
}

void Buck_Tick(volatile BuckPattern *pattern)
{
 if(pattern->stage==BUCK_CLOSED)return;
 const uint32_t step=pattern->stage==BUCK_PRECHARGE?BUCK_PRECHARGE_CYCLES:BUCK_STEP_CYCLES;
 if(++pattern->ticks<step)return;
 pattern->ticks=0;
 if(pattern->stage==BUCK_PRECHARGE){
  pattern->stage=BUCK_RAMP;
  pattern->duty=BUCK_START_PERMILLE;
 }else if(pattern->duty>=BUCK_RAMP_END_PERMILLE){
  pattern->stage=BUCK_CLOSED;
 }else{
  pattern->duty+=10U;
 }
}

/* Called only while Q3 is disabled. Zero CMP suppresses Q1, so Q2 can
 * maintain the input bootstrap without a reverse path from Vout. */
uint32_t Buck_UpdateLight(volatile BuckPattern *pattern,uint32_t mode,
                         uint16_t vout,uint16_t iout,const BuckLightLimits *limits)
{
 if(pattern->stage==BUCK_RAMP && vout>=limits->handoff)
  pattern->stage=BUCK_CLOSED;
 if(pattern->stage!=BUCK_CLOSED)return BUCK_LIGHT_NORMAL;

 if(mode==BUCK_LIGHT_NORMAL){
  if(iout>limits->enter_current || vout<limits->handoff)return mode;
  mode=BUCK_LIGHT_PULSE;
 }else if(iout>=limits->exit_current || vout<limits->exit_voltage){
  pattern->duty=BUCK_LIGHT_PULSE_PERMILLE;
  return BUCK_LIGHT_NORMAL;
 }
 if(vout>=limits->skip_high)mode=BUCK_LIGHT_SKIP;
 else if(vout<=limits->skip_low)mode=BUCK_LIGHT_PULSE;
 pattern->duty=mode==BUCK_LIGHT_SKIP?0U:BUCK_LIGHT_PULSE_PERMILLE;
 return mode;
}

