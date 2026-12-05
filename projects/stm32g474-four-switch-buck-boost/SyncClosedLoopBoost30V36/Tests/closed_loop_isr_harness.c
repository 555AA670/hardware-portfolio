/* Exercise the real ISR bodies extracted from main.c with memory-backed
 * registers. Mock cycle counts check guard logic, not Cortex-M execution time. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "boost_pattern.h"
#include "boost_voltage.h"

#define HRTIM_TIMERINDEX_TIMER_A 0
#define HRTIM_TIMERINDEX_TIMER_B 1
#define HRTIM_TIMISR_REP 1U
#define HRTIM_TIMICR_REPC 1U
#define HRTIM_OUTPUT_TA2 2U
#define GPIO_PIN_9 512U
enum { F_OC=2,F_OV=3,F_VIN=4,F_ADC=5,F_MAIN=13,F_Q3=14,F_PWM=16,F_SYNC_LOAD=17 };
typedef struct { uint32_t TIMxISR,TIMxICR,CNTxR,CMP1xR; } Timer;
static struct { Timer sTimerxRegs[2]; struct { uint32_t OENR; } sCommonRegs; } timer;
static struct { uint32_t CYCCNT; } dwt;
static struct { uint32_t IDR,AFR[2],OSPEEDR,MODER; } gpio;
static struct { uint16_t JDR1,JDR2,JDR3,JDR4; } adc_regs;
#define HRTIM1 (&timer)
#define DWT (&dwt)
#define GPIOA (&gpio)
#define ADC1 (&adc_regs)
#define __DMB() ((void)0)
#define __get_PRIMASK() 1U
#define OL_PWM_OUTPUTS 12U
#define HRTIM_OUTPUT_TA1 1U
#define OL_ALL_OUTPUTS 15U
typedef int ADC_HandleTypeDef;
static ADC_HandleTypeDef ol_adc1;
static volatile BoostPattern pattern;
static uint32_t cb_running,cb_ready,cb_fault,cb_sync,cb_control,sync_pending,sync_samples;
static uint32_t cb_input_cmp,cb_output_cmp,cb_q4_armed;
static uint32_t cb_pwm_count,cb_pwm_max,cb_pwm_gap_max,cb_pwm_reason;
static uint32_t cb_entry_phase_max,cb_publish_phase_max,cb_fault_entry_phase,cb_fault_elapsed;
static uint32_t pwm_last,adc_last,main_last,arm_pending;
static uint32_t cb_samples,cb_trace_count,cb_trace_frozen;
static struct { uint32_t cycles; uint16_t vin,vout,iin,iout,input_cmp,output_cmp,stage; } cb_trace[1024];
static uint16_t cb_raw[4];
static const uint16_t sync_vout_min_raw=BOOST_SYNC_ARM_VOUT_MV,sync_vout_max_raw=BOOST_SYNC_ARM_VOUT_MAX_MV;
static const uint16_t sync_vout_drop_raw=BOOST_SYNC_DROP_VOUT_MV,sync_iout_arm_raw=BOOST_SYNC_ARM_IOUT_MA,sync_iout_drop_raw=BOOST_SYNC_DROP_IOUT_MA;
static const uint16_t vin_min_raw=BENCH_VIN_MIN_MV,vin_max_raw=BENCH_VIN_MAX_MV,ov_raw=39000,oc_raw=8000;
static BoostVoltage voltage;
static uint32_t voltage_seeded;
static uint32_t q4_cost,q4_calls,sync_calls;
static uint32_t Lock(void) { return 0; }
static void Unlock(uint32_t previous) { (void)previous; }
static void StopLocked(uint32_t code)
{
 cb_running=cb_sync=cb_control=0;cb_fault=code;timer.sCommonRegs.OENR=0;
}
static void Stop(uint32_t code) { StopLocked(code); }
static void Board_ArmZero(void) { timer.sCommonRegs.OENR=12; }
static void Board_ArmBoost(void)
{
 assert(timer.sTimerxRegs[0].CMP1xR==BOOST_OUTPUT_START_COMPARE);
 ++q4_calls;dwt.CYCCNT+=q4_cost;timer.sCommonRegs.OENR|=1;
}
static void Board_FatalOff(void) { assert(0); }

#include "sync_arm_under_test.inc"

static uint32_t ArmSyncWithMockOen(uint32_t compare)
{
 uint32_t previous=timer.sCommonRegs.OENR;
 uint32_t armed=Board_TryArmSync(compare);
 timer.sCommonRegs.OENR|=previous; /* emulate write-one-to-enable */
 sync_calls+=armed;
 return armed;
}

#define Board_TryArmSync ArmSyncWithMockOen
#include "sync_isr_under_test.inc"
static uint32_t Millivolts(uint16_t raw) { return raw; }
#include "voltage_loop_under_test.inc"

static void tick(void)
{
 dwt.CYCCNT=pwm_last+BENCH_PWM_PERIOD_CYCLES;adc_last=main_last=dwt.CYCCNT;
 HRTIM1_TIMA_IRQHandler();
}

int main(void)
{
 cb_running=1;timer.sCommonRegs.OENR=12;
 timer.sTimerxRegs[0].TIMxISR=1;timer.sTimerxRegs[0].CNTxR=1600;
 pattern.stage=BOOST_INPUT_RAMP;pattern.ticks=BOOST_STEP_CYCLES-1U;
 pattern.input_permille=BOOST_INPUT_MAX_PERMILLE;
 cb_input_cmp=Boost_InputCompare(&pattern);cb_output_cmp=OL_PERIOD;
 assert(cb_input_cmp==25732);
 assert(OL_PERIOD-cb_input_cmp-BOOST_INPUT_DEAD_COUNTS==1304);
 tick();tick();tick();
 assert(q4_calls==0 && pattern.arm_wait==1 && cb_fault==0);
 timer.sTimerxRegs[1].CMP1xR=0x1234;
 q4_cost=499;tick();
 assert(q4_calls==1 && cb_fault==0 && cb_q4_armed && timer.sTimerxRegs[1].CMP1xR==0x1234);

 pattern.stage=BOOST_HOLD;pattern.output_permille=BOOST_OUTPUT_DIODE_PERMILLE;tick();
 assert(cb_output_cmp==BOOST_OUTPUT_DIODE_COMPARE);
 adc_regs.JDR1=30000;adc_regs.JDR2=36000;adc_regs.JDR3=4500;adc_regs.JDR4=3559;
 for(unsigned i=0;i<BOOST_SYNC_QUALIFY_SAMPLES-1U;i++)HAL_ADCEx_InjectedConvCpltCallback(&ol_adc1);
 assert(!sync_pending && !cb_sync);
 HAL_ADCEx_InjectedConvCpltCallback(&ol_adc1);
 assert(sync_pending && !cb_sync);
 cb_raw[3]=0;tick();assert(!sync_pending && !cb_sync && !sync_calls);
 for(unsigned i=0;i<BOOST_SYNC_QUALIFY_SAMPLES;i++)HAL_ADCEx_InjectedConvCpltCallback(&ol_adc1);
 timer.sTimerxRegs[1].CNTxR=800;
 tick();
 assert(sync_pending && !cb_sync && sync_calls==0);
 timer.sTimerxRegs[1].CNTxR=BOOST_SYNC_INPUT_ARM_MIN_PHASE+800;
 tick();
 assert(cb_sync && sync_calls==1 && timer.sCommonRegs.OENR==15 && cb_output_cmp==BOOST_OUTPUT_DIODE_COMPARE);
 assert(pattern.output_permille==BOOST_OUTPUT_RUN_PERMILLE);
 ControlVoltage();
 assert(!voltage_seeded);
 gpio.IDR=GPIO_PIN_9;
 tick();
 assert(cb_sync && cb_running && cb_fault==0 && sync_calls==1 &&
        cb_output_cmp==BOOST_OUTPUT_RUN_COMPARE && !cb_control);
 gpio.IDR=0;
 tick();
 assert(cb_control);
 adc_regs.JDR2=35590;adc_regs.JDR4=3559;HAL_ADCEx_InjectedConvCpltCallback(&ol_adc1);
 ControlVoltage();
 assert(voltage_seeded && pattern.output_permille==BOOST_OUTPUT_RUN_PERMILLE);
 for(unsigned i=0;i<1000;i++)ControlVoltage();
 assert(pattern.output_permille>BOOST_OUTPUT_RUN_PERMILLE && pattern.output_permille<=BOOST_OUTPUT_MAX_PERMILLE);
 adc_regs.JDR4=1800;HAL_ADCEx_InjectedConvCpltCallback(&ol_adc1);
 assert(!cb_running && cb_fault==F_SYNC_LOAD && !timer.sCommonRegs.OENR);

 cb_running=1;cb_sync=0;cb_fault=0;timer.sCommonRegs.OENR=13;
 adc_regs.JDR2=39000;adc_regs.JDR3=8000;HAL_ADCEx_InjectedConvCpltCallback(&ol_adc1);
 assert(cb_fault==F_OV && !cb_running && !timer.sCommonRegs.OENR);

 Boost_Reset(&pattern);
 for(unsigned i=0;i<OL_PWM_HZ*2U;i++)Boost_Tick(&pattern);
 assert(pattern.stage==BOOST_HOLD && pattern.output_permille==BOOST_OUTPUT_DIODE_PERMILLE);
 puts("Ramp, synchronous preload handoff, PI tracking, unload stop and OVP passed");
 return 0;
}
