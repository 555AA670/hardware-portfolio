#include "board.h"
#include "buck_pattern.h"
#include "buck_voltage.h"
#include "buck_voltage_fine.h"
#include "display_filter.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

enum { F_TEMP=1,F_OC=2,F_OV=3,F_VIN=4,F_ADC=5,F_STOP=9,F_PREFLIGHT=10,F_MAIN=13,F_Q3=14,F_PWM=16,F_SYNC_LOAD=17,F_PHASE=18 };
volatile uint32_t cb_running,cb_fault,cb_start_used,cb_done,cb_ready;
volatile uint32_t cb_samples,cb_pwm_count,cb_pwm_max,cb_pwm_gap_max,cb_pwm_reason;
volatile uint32_t cb_input_cmp,cb_refresh_armed;
volatile uint32_t cb_precharge_frames;
/* A high-priority PWM IRQ can interrupt a partially updated ADC sample.
 * Do not hand off either output pin until the entire sample is qualified. */
static volatile uint32_t cb_adc_qual_busy;
volatile uint32_t cb_fault_handoff;
static volatile uint32_t refresh_limited_cycles;
static volatile uint32_t cb_refresh_cmp_limit=BUCK_REFRESH_MAX_COMPARE;
static volatile uint32_t cb_redistribution_counts;
static volatile uint32_t cb_redistribution_epoch;
static BuckRedistribution redistribution;
static uint32_t redistribution_epoch;
static uint16_t redistribution_arm_raw;
static BuckShapeLimits shape_limits;
volatile uint32_t cb_sync;
static volatile uint32_t cb_light_mode,cb_light_epoch,cb_skip_entries;
static BuckLightLimits light_limits;
static uint32_t idle_phase_ok;
static volatile uint32_t sync_pending,sync_samples;
static uint16_t sync_vout_min_raw,sync_vout_max_raw;
static uint16_t sync_refresh_request_raw;
static uint16_t sync_vout_drop_raw,sync_iout_arm_raw,sync_iout_drop_raw;
volatile uint32_t cb_entry_phase_max,cb_publish_phase_max,cb_fault_entry_phase,cb_fault_elapsed;
volatile uint16_t cb_raw[4],cb_ntc[2];
typedef struct {uint32_t cycles;uint16_t vin,vout,iin,iout,input_cmp,output_cmp,stage;} Trace;
volatile Trace cb_trace[1024];
volatile uint32_t cb_trace_count,cb_trace_frozen;
static volatile BuckPattern pattern;
static BuckVoltage voltage;
static BuckVoltageFine fine_voltage;
/* Compare is computed by the 1 ms control task; no Q16 division in TIMB. */
static volatile uint32_t cb_fine_cmp;
/* Expected regular compare for the frozen, trimmed handoff command. */
static volatile uint32_t cb_handoff_cmp;
static uint32_t voltage_seeded,voltage_sync_mode,voltage_light_epoch;
static volatile uint32_t adc_last,main_last,pwm_last;
static volatile uint32_t start_pending,arm_pending,stop_ack,estop_ack,reject_ack,done_ack;
static uint32_t ntc_time[2],trace_read,trace_dump;
/* Display only. Protection still reads cb_raw and cb_ntc. */
static DisplayFilter display_iin,display_iout,display_ntc[2];
static uint16_t display_iin_raw,display_iout_raw,display_ntc_raw[2];
static uint16_t vin_min_raw,vin_max_raw,ov_raw,oc_raw,start_vout_raw,start_iin_raw;

static uint32_t Lock(void){uint32_t p=__get_PRIMASK();__disable_irq();return p;}
static void Unlock(uint32_t p){__set_PRIMASK(p);}
static uint32_t Millivolts(uint16_t raw)
{return(uint32_t)(((uint64_t)raw*ol_vdda_mv*20113U+2047500U)/4095000U);}
static uint16_t RawVoltage(uint32_t mv)
{return(uint16_t)(((uint64_t)mv*4095000U)/((uint64_t)ol_vdda_mv*20113U));}
static uint16_t RawCurrent(uint32_t ma)
{return(uint16_t)((ma*4095U+ol_vdda_mv*10U-1U)/(ol_vdda_mv*10U));}
static void StopLocked(uint32_t code)
{
 cb_running=0U;start_pending=arm_pending=sync_pending=0U;Board_GatesOff();cb_sync=0U;
 HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CMP1xR=0U;
 cb_input_cmp=0U;cb_refresh_armed=0U;
 cb_fine_cmp=0U;
 cb_handoff_cmp=0U;
 cb_precharge_frames=0U;
 cb_refresh_cmp_limit=BUCK_REFRESH_MAX_COMPARE;
 cb_redistribution_counts=0U;
 cb_light_mode=BUCK_LIGHT_NORMAL;
 cb_ready=0U;cb_start_used=cb_done=1U;
 if(code&&!cb_fault)cb_fault=code;
 cb_trace_frozen=1U;done_ack=1U;
}
static void Stop(uint32_t code){uint32_t p=Lock();StopLocked(code);Unlock(p);}

static uint32_t SyncCanArm(void)
{
 return cb_light_mode==BUCK_LIGHT_NORMAL && cb_raw[0]>=vin_min_raw && cb_raw[0]<=vin_max_raw &&
        cb_raw[1]>=sync_vout_min_raw && cb_raw[1]<=sync_vout_max_raw &&
        cb_raw[3]>=sync_iout_arm_raw && pattern.duty>BUCK_SYNC_DUTY_TRIM;
}

/* Timer B publishes the regulating input compare at each PWM boundary.
 * The ADC qualifies Q3 and shuts down all four channels on a trip. */
void HRTIM1_TIMB_IRQHandler(void)
{
 uint32_t entry=DWT->CYCCNT,gap,entry_phase,handoff=0U;
 if(!(HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].TIMxISR&HRTIM_TIMISR_REP))return;
 /* Sample CPU time first: the elapsed estimate conservatively includes
  * the subsequent counter-read latency rather than under-counting it. */
 entry=DWT->CYCCNT;
 entry_phase=HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CNTxR;
 if(entry_phase>cb_entry_phase_max)cb_entry_phase_max=entry_phase;
 HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].TIMxICR=HRTIM_TIMICR_REPC;
 ++cb_pwm_count;gap=entry-pwm_last;
 if(pwm_last&&gap>cb_pwm_gap_max)cb_pwm_gap_max=gap;pwm_last=entry;
 if(arm_pending){
  uint32_t p=Lock();arm_pending=0U;
  if(gap>BENCH_PWM_PERIOD_CYCLES*3U/2U){cb_pwm_reason=1U;StopLocked(F_PWM);}
  else if(!Buck_CanPublish(entry_phase,DWT->CYCCNT-entry)){
   cb_pwm_reason=2U;cb_fault_entry_phase=entry_phase;cb_fault_elapsed=DWT->CYCCNT-entry;StopLocked(F_PWM);
  }
  else if(entry-adc_last>BENCH_ADC_TIMEOUT)StopLocked(F_ADC);
  else if((GPIOA->IDR&GPIO_PIN_9)||(HRTIM1->sCommonRegs.OENR&HRTIM_OUTPUT_TA2))StopLocked(F_Q3);
  else{Buck_Reset(&pattern);main_last=entry;Board_ArmZero();cb_running=1U;cb_ready=0U;}
  Unlock(p);
  /* This period only arms CMP=0 (Q2 precharge). Its real elapsed time is
   * still checked below. Do not also execute the normal ramp/publish path
   * here: v2 combined both and took509cycles against the500cycle budget. */
  goto finished;
 }
 if(!cb_running||cb_fault)goto finished;
 {
  uint32_t compare,refresh_limit;
  /* ADC owns the one-off trim and 50 kHz qualification/charge counting.
   * The 150 kHz IRQ only publishes CMP and performs bounded pin handoffs. */
  const uint32_t sync=cb_sync,refresh=cb_refresh_armed,pending=sync_pending;
  if(gap>BENCH_PWM_PERIOD_CYCLES*3U/2U){cb_pwm_reason=1U;StopLocked(F_PWM);goto finished;}
  if(entry-adc_last>BENCH_ADC_TIMEOUT){StopLocked(F_ADC);goto finished;}
  if(entry-main_last>BENCH_MAIN_TIMEOUT){StopLocked(F_MAIN);goto finished;}
  /* Snapshot once. TA1 bit 0, TA2 bit 1, both input pins always enabled.
   * Checking the complete mask is stronger than the two prior bit tests. */
  const uint32_t expected=OL_PWM_OUTPUTS|(refresh?HRTIM_OUTPUT_TA1:0U)|(sync?HRTIM_OUTPUT_TA2:0U);
  if((HRTIM1->sCommonRegs.OENR&OL_ALL_OUTPUTS)!=expected || (sync&&!refresh) || (!sync&&(GPIOA->IDR&GPIO_PIN_9))){StopLocked(F_Q3);goto finished;}
  /* In the first regular slot the NEXT slot is also regular. If ADC's
   * frozen, precomputed command is already in the shadow, the complete
   * gate transaction needs no pattern tick, compare conversion, or slot
   * math. This dedicated path preserves the 500-cycle watchdog. */
  if(!sync && pending && !cb_adc_qual_busy && cb_handoff_cmp && cb_input_cmp==cb_handoff_cmp &&
     (!refresh || cb_precharge_frames>=BUCK_SYNC_BOOTSTRAP_FRAMES)){
   uint32_t a=HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].CNTxR;
   if(Buck_RefreshArmWindow(a) && (!refresh || a>=2U*BUCK_ALIGNMENT_MARGIN)){
    uint32_t p=Lock();
    if(!refresh){handoff=1U;if(Board_TryArmRefresh()){cb_refresh_armed=1U;cb_precharge_frames=0U;}}
    else{handoff=2U;if(Board_TryArmSync()){pattern.duty-=BUCK_SYNC_DUTY_TRIM;cb_sync=1U;sync_pending=0U;}}
    Unlock(p);
    /* Shadow already matches the next regular slot even if the board
     * helper deferred the pin switch after checking its own phase. */
    goto finished;
   }
  }
  if(!sync && pattern.stage!=BUCK_CLOSED)Buck_Tick(&pattern);
  compare=sync?cb_fine_cmp:0U;
  if(!compare)compare=Buck_InputCompare(pattern.duty);
  if(compare>BUCK_MAX_COMPARE){StopLocked(F_PWM);goto finished;}
  refresh_limit=cb_refresh_cmp_limit;
  /* Ramp/math are published from the 1ms main loop, not the PWM ISR. The
   * offset is impossible outside the already-qualified synchronous mode. */
  const uint32_t shift=(sync && refresh_limit==BUCK_SHAPED_REFRESH_COMPARE)?cb_redistribution_counts:0U;
  if((pending||refresh) && (compare>refresh_limit || shift)){
   uint32_t b=HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CNTxR;
   uint32_t a=HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].CNTxR;
   uint32_t end_b=HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CNTxR;
   if(b<entry_phase || end_b-b>=BUCK_PERIOD/2U-BUCK_ALIGNMENT_MARGIN){
    cb_pwm_reason=5U;cb_fault_entry_phase=entry_phase;cb_fault_elapsed=DWT->CYCCNT-entry;
    StopLocked(F_PWM);goto finished;
   }
   if(shift){
    const uint32_t slot=Buck_NextSlot(a,b);
    if(slot==2U)++refresh_limited_cycles;
    compare=Buck_CompareForSlot(slot,compare,refresh_limit,shift);
   }else if(Buck_NextSlotIsRefresh(a,b)){compare=refresh_limit;++refresh_limited_cycles;}
  }
  if(compare==cb_input_cmp){
   /* Only change bridge ownership when the existing shadow already
    * matches the required next slot. Avoid the transition work entirely
    * during the 10 ms charge wait; ADC continues to qualify the load. */
   /* pending is published only after ADC has checked all raw values.
    * The highest-priority IRQ snapshots it, and never arms while ADC is
    * in the middle of updating or rejecting a sample. Each board helper
    * independently checks the safe phase and output/config invariants. */
   if(!sync && !cb_adc_qual_busy && !pending && refresh){
     uint32_t p=Lock();handoff=3U;
     if(Board_TryDisarmRefresh()){cb_refresh_armed=0U;cb_precharge_frames=0U;++cb_light_epoch;}
     Unlock(p);
   }
   goto finished;
  }
  /* Use one cycle sample for deadline and max accounting. Reserve a further
   * 16 CPU cycles for the actual store; this is stricter, not a relaxation. */
  const uint32_t elapsed=DWT->CYCCNT-entry;
  const uint32_t phase=entry_phase+(elapsed+16U)*BUCK_TICKS_PER_CPU_CYCLE;
  if(elapsed>BENCH_PWM_BUDGET_CYCLES || entry_phase>=BUCK_PERIOD || phase>BUCK_PERIOD-BENCH_PUBLISH_MARGIN){
   cb_pwm_reason=2U;cb_fault_entry_phase=entry_phase;cb_fault_elapsed=elapsed;StopLocked(F_PWM);
  }else{
   HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CMP1xR=compare;
   cb_input_cmp=compare;
   if(phase>cb_publish_phase_max)cb_publish_phase_max=phase;
  }
 }
finished:
 {uint32_t elapsed=DWT->CYCCNT-entry;if(elapsed>cb_pwm_max)cb_pwm_max=elapsed;
  if(cb_running&&elapsed>BENCH_PWM_BUDGET_CYCLES){
   cb_pwm_reason=4U;cb_fault_entry_phase=entry_phase;cb_fault_elapsed=elapsed;cb_fault_handoff=handoff;StopLocked(F_PWM);
  }}
}
void HAL_ADCEx_InjectedConvCpltCallback(ADC_HandleTypeDef *adc)
{
 uint32_t now=DWT->CYCCNT;
 if(adc!=&ol_adc1)return;
 cb_adc_qual_busy=1U;
 cb_raw[0]=(uint16_t)ADC1->JDR1;cb_raw[1]=(uint16_t)ADC1->JDR2;
 cb_raw[2]=(uint16_t)ADC1->JDR3;cb_raw[3]=(uint16_t)ADC1->JDR4;
 adc_last=now;++cb_samples;
 if(!cb_running){cb_adc_qual_busy=0U;return;}
 if(!cb_trace_frozen){
  uint32_t n=cb_trace_count&1023U;
  cb_trace[n].cycles=now;cb_trace[n].vin=cb_raw[0];cb_trace[n].vout=cb_raw[1];
  cb_trace[n].iin=cb_raw[2];cb_trace[n].iout=cb_raw[3];
  cb_trace[n].input_cmp=(uint16_t)cb_input_cmp;cb_trace[n].output_cmp=cb_refresh_armed?BUCK_REFRESH_COMPARE:0U;
  cb_trace[n].stage=(uint16_t)pattern.stage;__DMB();++cb_trace_count;
 }
 if(cb_raw[1]>=ov_raw){Stop(F_OV);cb_adc_qual_busy=0U;return;}
 if(cb_raw[2]>=oc_raw){Stop(F_OC);cb_adc_qual_busy=0U;return;}
 if(cb_raw[0]<vin_min_raw||cb_raw[0]>vin_max_raw){Stop(F_VIN);cb_adc_qual_busy=0U;return;}
 if(!cb_sync){
  uint32_t p=Lock();
  if(cb_running&&!cb_sync){
   uint32_t previous=cb_light_mode;
   cb_light_mode=Buck_UpdateLight(&pattern,previous,cb_raw[1],cb_raw[3],&light_limits);
   if((previous==BUCK_LIGHT_NORMAL)!=(cb_light_mode==BUCK_LIGHT_NORMAL))
    ++cb_light_epoch;
   if(previous!=BUCK_LIGHT_SKIP && cb_light_mode==BUCK_LIGHT_SKIP)
    ++cb_skip_entries;
  }
  Unlock(p);
 }
 if(cb_sync){
  if(cb_raw[3]<sync_iout_drop_raw || cb_raw[1]<sync_vout_drop_raw)Stop(F_SYNC_LOAD);
  else{
   uint32_t before=cb_refresh_cmp_limit;
   cb_refresh_cmp_limit=Buck_UpdateRefreshLimit(before,cb_raw[1],cb_raw[3],&shape_limits);
   if(before!=cb_refresh_cmp_limit){cb_redistribution_counts=0U;++cb_redistribution_epoch;}
  }
 }else if(pattern.stage==BUCK_CLOSED && SyncCanArm() &&
          (sync_pending || cb_raw[1]>=sync_refresh_request_raw)){
  if(sync_pending){
   if(cb_refresh_armed && cb_precharge_frames<BUCK_SYNC_BOOTSTRAP_FRAMES)++cb_precharge_frames;
  }else if(sync_samples<BUCK_SYNC_SAMPLES && ++sync_samples==BUCK_SYNC_SAMPLES){
   /* Publish the reduced duty and qualification atomically. The next PWM
    * IRQ writes CMP before it can arm Q4; no math/state work in that IRQ. */
   uint32_t p=Lock();
   if(cb_running && !cb_sync && !sync_pending && pattern.stage==BUCK_CLOSED &&
      pattern.duty>BUCK_REFRESH_DUTY_TRIM+BUCK_SYNC_DUTY_TRIM){
    pattern.duty-=BUCK_REFRESH_DUTY_TRIM;++cb_light_epoch;
    cb_handoff_cmp=Buck_InputCompare(pattern.duty);
    cb_precharge_frames=0U;sync_pending=1U;
   }else sync_samples=0U;
   Unlock(p);
  }
 }else{
  sync_pending=sync_samples=0U;
  cb_precharge_frames=0U;
 }
 /* Release only after all protection and qualification state is committed. */
 __DMB();cb_adc_qual_busy=0U;
}
void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *adc){if(adc==&ol_adc1)Stop(F_ADC);}
#include "exception_handlers.inc"
#include "serial_transport.inc"

static void Start(void)
{
 uint32_t now,p=Lock();now=DWT->CYCCNT;
 if(!start_pending||cb_running||cb_fault){start_pending=0U;Unlock(p);return;}
 start_pending=0U;
 if(!cb_ready||now-adc_last>BENCH_ADC_TIMEOUT||cb_raw[0]<vin_min_raw||cb_raw[0]>vin_max_raw||
    cb_raw[1]>=start_vout_raw||cb_raw[2]>start_iin_raw||
    HAL_GetTick()-ntc_time[0]>100U||HAL_GetTick()-ntc_time[1]>100U||
    cb_ntc[0]<=BENCH_NTC_MIN||cb_ntc[1]<=BENCH_NTC_MIN||
    cb_ntc[0]>=BENCH_NTC_MAX||cb_ntc[1]>=BENCH_NTC_MAX||
    cb_pwm_max>BENCH_PWM_BUDGET_CYCLES||cb_pwm_gap_max>BENCH_PWM_PERIOD_CYCLES*3U/2U||
    (HRTIM1->sCommonRegs.OENR&OL_ALL_OUTPUTS)){StopLocked(F_PREFLIGHT);Unlock(p);return;}
 if(!Board_TimersAligned()){StopLocked(F_PHASE);Unlock(p);return;}
 cb_input_cmp=0U;cb_trace_count=cb_trace_frozen=0U;
 cb_fine_cmp=0U;
 cb_handoff_cmp=0U;
 cb_sync=sync_pending=sync_samples=0U;
 cb_precharge_frames=0U;
 cb_fault_handoff=0U;
 cb_refresh_cmp_limit=BUCK_REFRESH_MAX_COMPARE;
 cb_redistribution_counts=0U;redistribution.settled_ms=redistribution.permille=0U;
 cb_redistribution_epoch=redistribution_epoch=0U;
 cb_light_mode=BUCK_LIGHT_NORMAL;cb_light_epoch=cb_skip_entries=0U;
 voltage_seeded=voltage_sync_mode=voltage_light_epoch=0U;
 cb_refresh_armed=0U;cb_ready=0U;arm_pending=1U;
 Unlock(p);Log("CMD START ACCEPT fw=%s BUCK voltageLoop=1 timedStop=0 manualStart=1\r\n",BENCH_FW_ID);
}
static int Temperature(uint16_t raw)
{
 if(raw==0U||raw>=4095U)return-9999;
 return(int)((1.0f/(1.0f/298.15f+logf((4095.0f-raw)/raw)/3380.0f)-273.15f)*10.0f);
}
static void Status(void)
{
 uint16_t a[4],n[2];uint32_t running,fault,used,done,ready,stage,duty,bcmp,sync,control,refresh,light,shaped,precharge,pending,shift,finecmp,p=Lock();
 for(uint32_t k=0;k<4;++k)a[k]=cb_raw[k];n[0]=cb_ntc[0];n[1]=cb_ntc[1];
 running=cb_running;fault=cb_fault;used=cb_start_used;done=cb_done;ready=cb_ready;
 stage=pattern.stage;duty=running?pattern.duty:0U;
 bcmp=cb_input_cmp;sync=cb_sync;refresh=cb_refresh_armed;
 finecmp=sync?cb_fine_cmp:0U;
 precharge=cb_precharge_frames;pending=sync_pending;
 light=running?cb_light_mode:BUCK_LIGHT_NORMAL;
 shaped=cb_refresh_cmp_limit==BUCK_SHAPED_REFRESH_COMPARE;
 shift=(sync&&shaped)?cb_redistribution_counts:0U;
 control=running&&stage==BUCK_CLOSED;Unlock(p);
 {uint32_t vi=Millivolts(a[0]),vo=Millivolts(a[1]),ii=(uint32_t)display_iin_raw*ol_vdda_mv*10U/4095U;
  uint32_t io=(uint32_t)display_iout_raw*ol_vdda_mv*10U/4095U;
  int t0=Temperature(display_ntc_raw[0]),t1=Temperature(display_ntc_raw[1]);
  Log("BUCK run=%lu stage=%lu ref=36000mV skip=%u fault=%lu fcode=%lu startUsed=%lu testDone=%lu fw=%s manualStart=1 ready=%lu ctrl=%lu sync=%lu load=%u Vfb=%lumV duty=%lu.%01lu%% cmp=%lu OEN=%03lX light=%lu\r\n",
   (unsigned long)running,(unsigned long)stage,(unsigned)(light==BUCK_LIGHT_SKIP),(unsigned long)(fault!=0U),(unsigned long)fault,
   (unsigned long)used,(unsigned long)done,BENCH_FW_ID,(unsigned long)ready,(unsigned long)control,(unsigned long)sync,a[3]>20U,
   (unsigned long)vo,(unsigned long)(duty/10U),(unsigned long)(duty%10U),(unsigned long)bcmp,(unsigned long)HRTIM1->sCommonRegs.OENR,(unsigned long)light);
  Log("VREF=%lumV Vin=%lu.%02luV Vout=%lu.%02luV Iin=%lu.00mA Iout=%lu.00mA NTC0=%s%d.%dC NTC1=%s%d.%dC\r\n",
   (unsigned long)ol_vdda_mv,(unsigned long)(vi/1000U),(unsigned long)(vi%1000U/10U),
   (unsigned long)(vo/1000U),(unsigned long)(vo%1000U/10U),(unsigned long)ii,(unsigned long)io,
   t0<0?"-":"",abs(t0)/10,abs(t0)%10,t1<0?"-":"",abs(t1)/10,abs(t1)%10);
  Log("BUCKMODE loop=%lu Q1=%lu.%01lu%% Q2=COMP Q3=%s Q4=%s cmpB=%lu pwmMaxCycles=%lu gapMaxCycles=%lu samples=%lu reason=%lu\r\n",
   (unsigned long)control,(unsigned long)(duty/10U),(unsigned long)(duty%10U),
   sync?"COMP":"OFF",refresh?"REFRESH":"OFF",(unsigned long)bcmp,(unsigned long)cb_pwm_max,
   (unsigned long)cb_pwm_gap_max,(unsigned long)cb_samples,(unsigned long)cb_pwm_reason);
  if(control&&light!=BUCK_LIGHT_NORMAL){
   Log("BUCKCTRL light=%lu skip=%u pulseDuty=%u.%01u%% low=%umV high=%umV skipEntries=%lu\r\n",
    (unsigned long)light,(unsigned)(light==BUCK_LIGHT_SKIP),BUCK_LIGHT_PULSE_PERMILLE/10U,
    BUCK_LIGHT_PULSE_PERMILLE%10U,BUCK_SKIP_LOW_MV,BUCK_SKIP_HIGH_MV,(unsigned long)cb_skip_entries);
  }else if(control){
   uint32_t ceiling=shaped?BUCK_SHAPED_REFRESH_PERMILLE:BUCK_REFRESH_MAX_PERMILLE;
   uint32_t refresh_duty=(!refresh&&!pending)||duty<ceiling?duty:ceiling;
   uint32_t shift_permille=(shift*1000U+BUCK_PERIOD/2U)/BUCK_PERIOD;
   uint32_t first=duty+shift_permille;if(first>BUCK_MAX_PERMILLE)first=BUCK_MAX_PERMILLE;
   refresh_duty=refresh_duty>shift_permille?refresh_duty-shift_permille:0U;
   uint32_t avg=(first+duty+refresh_duty)*10U/BUCK_INPUTS_PER_REFRESH;
   Log("BUCKCTRL ref=36000mV filtered=%lumV integralQ10=%ld dutyMax=%u.%01u%% refreshDuty=%lu.%01lu%% avgDuty=%lu.%02lu%% refreshLimitedCycles=%lu shape=%lu refreshArmed=%lu syncPending=%lu prechargeFrames=%lu shiftPermille=%lu firstDuty=%lu.%01lu%% fineCmp=%lu finePI=%lu\r\n",
    (unsigned long)(sync?fine_voltage.filtered_mv:voltage.filtered_mv),(long)(sync?fine_voltage.integral_q16/64:voltage.integral_q10),BUCK_MAX_PERMILLE/10U,BUCK_MAX_PERMILLE%10U,
    (unsigned long)(refresh_duty/10U),(unsigned long)(refresh_duty%10U),
    (unsigned long)(avg/100U),(unsigned long)(avg%100U),(unsigned long)refresh_limited_cycles,(unsigned long)shaped,
    (unsigned long)refresh,(unsigned long)pending,(unsigned long)precharge,(unsigned long)shift_permille,
    (unsigned long)(first/10U),(unsigned long)(first%10U),(unsigned long)finecmp,(unsigned long)(sync&&finecmp!=0U));
  }
  Log("BUCK TIMING idlePhaseOK=%lu entryMax=%lu publishMax=%lu publishDeadline=%u faultEntry=%lu faultElapsed=%lu faultHandoff=%lu\r\n",
   (unsigned long)idle_phase_ok,(unsigned long)cb_entry_phase_max,(unsigned long)cb_publish_phase_max,BUCK_PERIOD-BENCH_PUBLISH_MARGIN,
   (unsigned long)cb_fault_entry_phase,(unsigned long)cb_fault_elapsed,(unsigned long)cb_fault_handoff);
  Log("BUCK RAW Iin=%u Iout=%u displayIin=%u displayIout=%u NTC0=%u NTC1=%u displayNTC0=%u displayNTC1=%u median=3 iir=8\r\n",
   a[2],a[3],display_iin_raw,display_iout_raw,n[0],n[1],display_ntc_raw[0],display_ntc_raw[1]);
 }
}

/* No per-period division or ramp state changes in the PWM ISR. A fall out
 * of the existing shape qualification masks the published offset there
 * immediately, even if the next 1ms main tick has not occurred yet. */
static void UpdateRedistribution(void)
{
 uint32_t p=Lock();
 uint16_t v=cb_raw[1],i=cb_raw[3];
 uint32_t enabled=cb_running && cb_sync && cb_refresh_cmp_limit==BUCK_SHAPED_REFRESH_COMPARE;
 uint32_t epoch=cb_redistribution_epoch;
 Unlock(p);
 if(epoch!=redistribution_epoch){redistribution.settled_ms=redistribution.permille=0U;redistribution_epoch=epoch;}
 enabled=enabled && v>=shape_limits.arm_voltage && i>=shape_limits.drop_current;
 uint32_t counts=Buck_RedistributionStep(&redistribution,enabled,v>=redistribution_arm_raw && i>=shape_limits.arm_current);
 p=Lock();
 if(cb_running && cb_sync && cb_refresh_cmp_limit==BUCK_SHAPED_REFRESH_COMPARE && cb_redistribution_epoch==epoch &&
    cb_raw[1]>=shape_limits.arm_voltage && cb_raw[3]>=shape_limits.drop_current)cb_redistribution_counts=counts;
 else cb_redistribution_counts=0U;
 Unlock(p);
}
static void ControlVoltage(void)
{
 uint32_t p=Lock();
 uint32_t active=cb_running && !cb_fault && pattern.stage==BUCK_CLOSED && !sync_pending &&
                 cb_light_mode==BUCK_LIGHT_NORMAL;
 uint16_t raw=cb_raw[1];
 uint32_t duty=pattern.duty,sync=cb_sync,epoch=cb_light_epoch;
 Unlock(p);
 if(!active)return;

 BuckVoltage next=voltage;
 BuckVoltageFine fine_next=fine_voltage;
 uint32_t mv=Millivolts(raw);
 uint32_t track=!voltage_seeded || voltage_sync_mode!=sync || voltage_light_epoch!=epoch;
 uint32_t fine_cmp=0U;
 if(sync){
  /* Bumpless handoff from the existing integer duty and mode trim. */
  if(track)BuckFineTrack(&fine_next,duty,mv);
  else BuckFineUpdate(&fine_next,mv);
  duty=BuckFinePermille(fine_next.duty_q16);
  fine_cmp=BuckFineCompare(fine_next.duty_q16);
 }else{
  if(track)BuckVoltage_Track(&next,duty,mv);
  else duty=BuckVoltage_Update(&next,mv);
 }

 p=Lock();
 active=cb_running && !cb_fault && cb_sync==sync && !sync_pending &&
        cb_light_mode==BUCK_LIGHT_NORMAL && cb_light_epoch==epoch;
 if(active){pattern.duty=duty;cb_fine_cmp=fine_cmp;}
 Unlock(p);
 if(active){if(sync)fine_voltage=fine_next;else voltage=next;voltage_seeded=1U;voltage_sync_mode=sync;voltage_light_epoch=epoch;}
}

int main(void)
{
 uint32_t next_ntc=0U,next_status=0U,next_display=0U,next_control=0U,index=0U;
 Board_GatesOff();HAL_Init();Board_Init();
 HAL_NVIC_SetPriority(HRTIM1_TIMB_IRQn,0U,0U);HAL_NVIC_SetPriority(ADC1_2_IRQn,1U,0U);
 HAL_NVIC_SetPriority(USART1_IRQn,2U,0U);HAL_NVIC_SetPriority(SysTick_IRQn,3U,0U);
 vin_min_raw=RawVoltage(BENCH_VIN_MIN_MV);vin_max_raw=RawVoltage(BENCH_VIN_MAX_MV);
 ov_raw=RawVoltage(BENCH_OVP_MV);oc_raw=RawCurrent(BENCH_OCP_MA);
 light_limits.handoff=RawVoltage(BUCK_HANDOFF_MV);
 light_limits.enter_current=RawCurrent(BUCK_LIGHT_ENTER_MA);
 light_limits.exit_current=RawCurrent(BUCK_LIGHT_EXIT_MA);
 light_limits.exit_voltage=RawVoltage(BUCK_LIGHT_EXIT_MV);
 light_limits.skip_high=RawVoltage(BUCK_SKIP_HIGH_MV);
 light_limits.skip_low=RawVoltage(BUCK_SKIP_LOW_MV);
 shape_limits.arm_current=RawCurrent(BUCK_SHAPE_ARM_MA);
 shape_limits.drop_current=RawCurrent(BUCK_SHAPE_DROP_MA);
 shape_limits.arm_voltage=RawVoltage(BUCK_SHAPE_ARM_MV);
 shape_limits.drop_voltage=RawVoltage(BUCK_SHAPE_DROP_MV);
 redistribution_arm_raw=RawVoltage(BUCK_REDIST_ARM_MV);
 sync_vout_min_raw=RawVoltage(BUCK_SYNC_VOUT_MIN_MV);
 sync_vout_max_raw=RawVoltage(BUCK_SYNC_VOUT_MAX_MV);
 sync_refresh_request_raw=RawVoltage(BUCK_SYNC_REFRESH_REQUEST_MV);
 sync_vout_drop_raw=RawVoltage(BUCK_SYNC_DROP_VOUT_MV);
 sync_iout_arm_raw=RawCurrent(BUCK_SYNC_IOUT_MA);sync_iout_drop_raw=RawCurrent(BUCK_SYNC_DROP_MA);
 start_vout_raw=RawVoltage(1500U);start_iin_raw=(uint16_t)((200U*4095U)/(ol_vdda_mv*10U));
 for(uint32_t k=0;k<2;++k){
  cb_ntc[k]=Board_ReadNtc(k);ntc_time[k]=HAL_GetTick();
  display_ntc_raw[k]=FilterDisplay(&display_ntc[k],cb_ntc[k]);
 }
 main_last=DWT->CYCCNT;Board_StartSampling();
 if(HAL_UART_Receive_IT(&ol_uart,&rx,1U)!=HAL_OK)Board_FatalOff();
 Log("=== G474 FSBB boot: USART1 PC4(TX)/PC5(RX) 115200 8N1 ===\r\nTEST fw=%s BOOT OFF; HUMAN START once; SYNC BUCK VOLTAGE CLOSED LOOP Vin=47.5..48.5V inputHz=%u outputRefreshHz=%u Q1max=%upermille refreshMax=%upermille Q3=LOAD_QUALIFIED OVP=39V OCPmA=8000 deadtimeNs=120 timedStop=0\r\n",
  BENCH_FW_ID,BUCK_PWM_HZ,BUCK_REFRESH_HZ,BUCK_MAX_PERMILLE,BUCK_REFRESH_MAX_PERMILLE);
 for(;;){
  uint32_t ms=HAL_GetTick();main_last=DWT->CYCCNT;
  if(cb_samples&&(int32_t)(ms-next_display)>=0){
   uint16_t iin,iout;uint32_t p=Lock();iin=cb_raw[2];iout=cb_raw[3];Unlock(p);
   display_iin_raw=FilterDisplay(&display_iin,iin);display_iout_raw=FilterDisplay(&display_iout,iout);
   next_display=ms+1U;
  }
  if((int32_t)(ms-next_control)>=0){next_control=ms+1U;UpdateRedistribution();ControlVoltage();}
  if(!cb_start_used&&!cb_fault&&ms>=200U&&cb_samples>=1000U){
   uint32_t p=Lock();cb_ready=(idle_phase_ok&&cb_pwm_max<=BENCH_PWM_BUDGET_CYCLES&&
    cb_pwm_gap_max<=BENCH_PWM_PERIOD_CYCLES*3U/2U&&DWT->CYCCNT-adc_last<BENCH_ADC_TIMEOUT);Unlock(p);
  }
  if((int32_t)(ms-next_ntc)>=0){
   uint16_t value=Board_ReadNtc(index);cb_ntc[index]=value;ntc_time[index]=ms;
   if(cb_running&&(value<=BENCH_NTC_MIN||value>=BENCH_NTC_MAX))Stop(F_TEMP);
   display_ntc_raw[index]=FilterDisplay(&display_ntc[index],value);
   index^=1U;next_ntc=ms+10U;
  }
  if(start_pending)Start();
  if(stop_ack&&Log("CMD STOP ACCEPT; outputs OFF\r\n"))stop_ack=0U;
  if(estop_ack&&Log("CMD ESTOP LATCHED; outputs OFF; reset required\r\n"))estop_ack=0U;
  if(reject_ack&&Log("CMD START REJECT locked=1\r\n"))reject_ack=0U;
  if(done_ack&&Log("TEST DONE fw=%s fault=%lu OEN=%03lX startUsed=1\r\n",BENCH_FW_ID,
      (unsigned long)cb_fault,(unsigned long)HRTIM1->sCommonRegs.OENR))done_ack=0U;
  if((int32_t)(ms-next_status)>=0){
   next_status=ms+250U;
   uint32_t p=Lock();
   if(!cb_running)idle_phase_ok=Board_TimersAligned();
   Unlock(p);
   Status();
  }
  if(trace_dump&&!cb_running){
   uint32_t total=cb_trace_count,count=total<1024U?total:1024U;
   if(trace_read<count){
    const volatile Trace *t=&cb_trace[(total-count+trace_read)&1023U];
    if(Log("BUCKTRACE,%lu,%lu,%u,%u,%u,%u,%u,%u,%u\r\n",(unsigned long)trace_read,
     (unsigned long)t->cycles,t->vin,t->vout,t->iin,t->iout,t->input_cmp,t->output_cmp,t->stage))++trace_read;
   }else if(Log("BUCKTRACE END samples=%lu clockHz=%u ADC=%u\r\n",(unsigned long)count,OL_CLOCK_HZ,BUCK_REFRESH_HZ))trace_dump=0U;
  }
 }
}
