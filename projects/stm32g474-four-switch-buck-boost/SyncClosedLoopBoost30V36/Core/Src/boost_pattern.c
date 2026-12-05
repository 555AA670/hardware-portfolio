#include "boost_pattern.h"
uint32_t Boost_CanPublish(uint32_t phase_at_entry,uint32_t elapsed_cpu_cycles)
{
 /* HRTIM MUL32: use ENTRY phase plus elapsed wall time. Reading CNT after
  * doing the arm work and treating it as entry latency caused v1 code16.
  * Test elapsed first to bound arithmetic and detect a crossed PWM period. */
 if(phase_at_entry>=OL_PERIOD || elapsed_cpu_cycles>BENCH_PWM_BUDGET_CYCLES)return 0U;
 return phase_at_entry+elapsed_cpu_cycles*BOOST_COUNTER_PER_CPU_CYCLE <=
        OL_PERIOD-BOOST_PUBLISH_MARGIN_COUNTS;
}
void Boost_Reset(volatile BoostPattern *s)
{s->stage=BOOST_PRECHARGE;s->ticks=s->input_permille=s->output_permille=s->arm_wait=0U;}
void Boost_Tick(volatile BoostPattern *s)
{
 if(s->stage==BOOST_HOLD)return;
 if(++s->ticks<BOOST_STEP_CYCLES)return;
 s->ticks=0U;
 if(s->stage==BOOST_PRECHARGE){s->stage=BOOST_INPUT_RAMP;s->input_permille=50U;}
 else if(s->stage==BOOST_INPUT_RAMP){
  if(s->input_permille<BOOST_INPUT_MAX_PERMILLE)s->input_permille+=10U;
  else{s->stage=BOOST_OUTPUT_RAMP;s->output_permille=BOOST_OUTPUT_START_PERMILLE;s->arm_wait=4U;}
 }else if(s->stage==BOOST_OUTPUT_RAMP){
  uint32_t duty=s->output_permille;
  if(duty==BOOST_OUTPUT_DIODE_PERMILLE)s->stage=BOOST_HOLD;
  else if(duty+BOOST_OUTPUT_RAMP_STEP_PERMILLE<BOOST_OUTPUT_DIODE_PERMILLE)
   s->output_permille=duty+BOOST_OUTPUT_RAMP_STEP_PERMILLE;
  else s->output_permille=BOOST_OUTPUT_DIODE_PERMILLE;
 }
}
uint32_t Boost_InputCompare(const volatile BoostPattern *s)
{return s->input_permille?OL_PERIOD*s->input_permille/1000U+BOOST_INPUT_DEAD_COUNTS:0U;}
uint32_t Boost_OutputCompare(const volatile BoostPattern *s)
{/* Q4 rises one dead time after CMP. Keep the command in effective duty. */
 uint32_t duty=s->output_permille;
 return duty?OL_PERIOD*(1000U-duty)/1000U-BOOST_DEAD_PWM_COUNTS:OL_PERIOD;
}
