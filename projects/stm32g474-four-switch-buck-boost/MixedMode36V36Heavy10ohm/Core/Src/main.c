#include "board.h"
#include "mixed_policy.h"
#include "display_filter.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

enum { F_TEMP=1,F_OC=2,F_OV=3,F_VIN=4,F_ADC=5,F_STOP=9,F_PREFLIGHT=10,
       F_MAIN=13,F_PHASE=14,F_PWM=16,F_LOAD=17 };
volatile uint32_t cb_running,cb_fault,cb_start_used,cb_done,cb_ready,cb_samples;
volatile uint32_t cb_input_cmp,cb_output_cmp,cb_sync,cb_stage;
volatile uint32_t cb_pwm_max,cb_pwm_gap_max,cb_pwm_reason,cb_handoff_count;
volatile uint32_t cb_requested_b,cb_requested_a;
volatile uint16_t cb_raw[4],cb_ntc[2];
static volatile uint32_t arm_pending,start_pending,sync_pending;
static volatile uint32_t adc_last,main_last,pwm_last;
static volatile uint32_t stop_ack,estop_ack,reject_ack,done_ack;
static volatile uint32_t trace_dump,trace_read,trace_count;
typedef struct {uint32_t cycles;uint16_t vin,vout,iin,iout,b,a,stage;} Trace;
static volatile Trace trace[1024];
static uint16_t vin_min_raw,vin_max_raw,ov_raw,oc_raw,start_vo_raw,start_ii_raw;
static uint16_t sync_start_raw,sync_hold_raw,sync_drop_raw,async_ov_raw,io_arm_raw,io_drop_raw,io_max_raw;
static uint16_t display_raw[4];
static DisplayFilter filters[4];
static uint32_t ntc_time[2],run_since,qual;
static float ramp_d1;
static MixedControl regulator;
static uint32_t control_seeded;

static uint32_t Lock(void){uint32_t p=__get_PRIMASK();__disable_irq();return p;}
static void Unlock(uint32_t p){__set_PRIMASK(p);}
static uint32_t Millivolts(uint16_t raw)
{return(uint32_t)(((uint64_t)raw*ol_vdda_mv*20113U+2047500U)/4095000U);}
static uint16_t RawVoltage(uint32_t mv)
{return(uint16_t)(((uint64_t)mv*4095000U)/((uint64_t)ol_vdda_mv*20113U));}
static uint32_t Milliamps(uint16_t raw)
{return(uint32_t)raw*ol_vdda_mv*10U/4095U;}
static uint16_t RawCurrent(uint32_t ma)
{return(uint16_t)((ma*4095U+ol_vdda_mv*10U-1U)/(ol_vdda_mv*10U));}
static void StopLocked(uint32_t code)
{
 cb_running=0U;arm_pending=start_pending=sync_pending=0U;Board_GatesOff();
 cb_ready=0U;cb_start_used=cb_done=1U;cb_sync=0U;cb_input_cmp=0U;cb_output_cmp=0U;
 if(code&&!cb_fault)cb_fault=code;
 HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CMP1xR=0U;
 HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].CMP3xR=Mix_Q4End(MIX_ASYNC_D4);
 done_ack=1U;
}
static void Stop(uint32_t code){uint32_t p=Lock();StopLocked(code);Unlock(p);}

/* Only this ISR publishes the paired compares. Each preload transfers on
 * its own periodic repetition boundary; both timers are phase checked.
 * No software-update event, no per-cycle OEN modulation. */
void HRTIM1_TIMB_IRQHandler(void)
{
 uint32_t entry=DWT->CYCCNT,gap=entry-pwm_last,p,phase,b,a,expected,elapsed;
 if(!(HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].TIMxISR&HRTIM_TIMISR_REP))return;
 HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].TIMxICR=HRTIM_TIMICR_REPC;
 pwm_last=entry;if(gap>cb_pwm_gap_max&&cb_running)cb_pwm_gap_max=gap;
 if(arm_pending){
  p=Lock();
  if(!Board_TimersAligned()){StopLocked(F_PHASE);}
  else if(entry-adc_last>BENCH_ADC_TIMEOUT){StopLocked(F_ADC);}
  else if(Board_ArmZero()){arm_pending=0U;cb_running=1U;cb_stage=1U;main_last=entry;}
  Unlock(p);goto finished;
 }
 if(!cb_running)return;
 if(gap>BENCH_PWM_PERIOD_CYCLES*3U/2U){cb_pwm_reason=1U;Stop(F_PWM);return;}
 if(entry-adc_last>BENCH_ADC_TIMEOUT){Stop(F_ADC);return;}
 if(entry-main_last>BENCH_MAIN_TIMEOUT){Stop(F_MAIN);return;}
 expected=OL_PWM_OUTPUTS|HRTIM_OUTPUT_TA1|(cb_sync?HRTIM_OUTPUT_TA2:0U);
 if((HRTIM1->sCommonRegs.OENR&OL_ALL_OUTPUTS)!=expected ||
    (!cb_sync&&(GPIOA->IDR&GPIO_PIN_9))){Stop(F_PHASE);return;}
 b=cb_requested_b;a=cb_requested_a;
 if(b!=cb_input_cmp||a!=cb_output_cmp){
  phase=HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CNTxR;
  if(phase>=BUCK_PERIOD-BENCH_PUBLISH_MARGIN||!Board_TimersAligned()||
     !Mix_ValidPair(b,a,cb_sync||sync_pending)){cb_pwm_reason=2U;Stop(F_PWM);return;}
  HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].CMP3xR=a;
  HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CMP1xR=b;
  __DMB();cb_output_cmp=a;cb_input_cmp=b;
  if(HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CNTxR>=BUCK_PERIOD-512U){
   cb_pwm_reason=3U;Stop(F_PWM);return;
  }
 }else if(sync_pending&&!cb_sync){
  /* At least one REP after writing new compares. Enable Q3 only during
   * Q4-off phase with valid, continuously loaded feedback. */
  if(cb_raw[1]<sync_hold_raw||cb_raw[3]<io_arm_raw){Stop(F_LOAD);return;}
  p=Lock();
  if(Board_TryArmSync()){cb_sync=1U;sync_pending=0U;cb_stage=4U;++cb_handoff_count;}
  Unlock(p);
 }
finished:
 elapsed=DWT->CYCCNT-entry;if(elapsed>cb_pwm_max)cb_pwm_max=elapsed;
 if(cb_running&&elapsed>BENCH_PWM_BUDGET_CYCLES){cb_pwm_reason=4U;Stop(F_PWM);}
}
void HAL_ADCEx_InjectedConvCpltCallback(ADC_HandleTypeDef *adc)
{
 uint32_t n,now=DWT->CYCCNT;
 if(adc!=&ol_adc1)return;
 cb_raw[0]=(uint16_t)ADC1->JDR1;cb_raw[1]=(uint16_t)ADC1->JDR2;
 cb_raw[2]=(uint16_t)ADC1->JDR3;cb_raw[3]=(uint16_t)ADC1->JDR4;
 adc_last=now;++cb_samples;
 if(!cb_running)return;
 n=trace_count&1023U;trace[n].cycles=now;trace[n].vin=cb_raw[0];
 trace[n].vout=cb_raw[1];trace[n].iin=cb_raw[2];trace[n].iout=cb_raw[3];
 trace[n].b=(uint16_t)cb_input_cmp;trace[n].a=(uint16_t)cb_output_cmp;
 trace[n].stage=(uint16_t)cb_stage;++trace_count;
 if(cb_raw[1]>=ov_raw){Stop(F_OV);return;}
 if(cb_raw[2]>=oc_raw){Stop(F_OC);return;}
 if(cb_raw[0]<vin_min_raw||cb_raw[0]>vin_max_raw){Stop(F_VIN);return;}
 if(cb_raw[3]>io_max_raw ||
    (cb_sync&&(cb_raw[3]<io_drop_raw||cb_raw[1]<sync_drop_raw)) ||
    (!cb_sync&&cb_raw[1]>=async_ov_raw&&cb_raw[3]<io_drop_raw)){Stop(F_LOAD);return;}
}
void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *adc){if(adc==&ol_adc1)Stop(F_ADC);}
#include "exception_handlers.inc"
#include "serial_transport.inc"

static void Start(void)
{
 uint32_t p=Lock(),now=DWT->CYCCNT;
 if(!start_pending||cb_running||cb_fault){start_pending=0U;Unlock(p);return;}
 start_pending=0U;
 if(!cb_ready||now-adc_last>BENCH_ADC_TIMEOUT||cb_raw[0]<vin_min_raw||
    cb_raw[0]>vin_max_raw||cb_raw[1]>=start_vo_raw||cb_raw[2]>start_ii_raw||
    HAL_GetTick()-ntc_time[0]>100U||HAL_GetTick()-ntc_time[1]>100U||
    cb_ntc[0]<=BENCH_NTC_MIN||cb_ntc[1]<=BENCH_NTC_MIN||
    cb_ntc[0]>=BENCH_NTC_MAX||cb_ntc[1]>=BENCH_NTC_MAX||
    (HRTIM1->sCommonRegs.OENR&OL_ALL_OUTPUTS)||!Board_TimersAligned()){
  StopLocked(F_PREFLIGHT);Unlock(p);return;
 }
 cb_input_cmp=cb_requested_b=0U;
 cb_output_cmp=cb_requested_a=Mix_Q4End(MIX_ASYNC_D4);
 cb_stage=cb_sync=sync_pending=0U;qual=0U;control_seeded=0U;ramp_d1=0.0f;
 trace_count=0U;run_since=HAL_GetTick();cb_ready=0U;arm_pending=1U;
 Unlock(p);Log("CMD START ACCEPT fw=%s manualStart=1 MIXED\r\n",BENCH_FW_ID);
}
static void Control(uint32_t ms)
{
 uint32_t p,stage,b,a,elapsed,actual_b;uint16_t vraw,iraw,viraw;
 if(!cb_running)return;
 p=Lock();stage=cb_stage;vraw=cb_raw[1];viraw=cb_raw[0];iraw=cb_raw[3];actual_b=cb_input_cmp;Unlock(p);
 elapsed=ms-run_since;
 if(stage==3U){
  if(elapsed>900U&&!cb_sync)Stop(F_LOAD);
  return;
 }
 if(!cb_sync){
  if(elapsed>800U){Stop(F_LOAD);return;}
  if(elapsed<=10U)return;
  if(qual==0U)ramp_d1=Mix_Clamp((elapsed-10U)*.0015f,0.0f,.88f);
  if((vraw>=sync_start_raw||(qual&&vraw>=sync_hold_raw))&&iraw>=io_arm_raw)++qual;
  else qual=0U;
  if(qual>=10U){
   if(actual_b<=BUCK_DEAD_PWM_COUNTS){Stop(F_LOAD);return;}
   Mix_Track(&regulator,Millivolts(vraw)*.001f,Millivolts(viraw)*.001f,
             (actual_b-BUCK_DEAD_PWM_COUNTS)/(float)BUCK_PERIOD);
   b=Mix_Q1Compare(Mix_D1(regulator.x));a=Mix_Q4Compare(regulator.x);
   p=Lock();
   if(cb_running&&!cb_sync){cb_requested_b=b;cb_requested_a=a;cb_stage=3U;sync_pending=1U;control_seeded=1U;}
   Unlock(p);return;
  }
  b=Mix_Q1Compare(ramp_d1);a=Mix_Q4End(MIX_ASYNC_D4);
  p=Lock();if(cb_running&&!cb_sync){cb_stage=2U;cb_requested_b=b;cb_requested_a=a;}Unlock(p);
 }else{
  if(!control_seeded){Stop(F_LOAD);return;}
  Mix_Update(&regulator,Millivolts(vraw)*.001f,Millivolts(viraw)*.001f);
  b=Mix_Q1Compare(Mix_D1(regulator.x));a=Mix_Q4Compare(regulator.x);
  p=Lock();if(cb_running&&cb_sync){cb_requested_b=b;cb_requested_a=a;}Unlock(p);
 }
}
static int Temperature(uint16_t raw)
{
 if(raw==0U||raw>=4095U)return-9999;
 return(int)((1.0f/(1.0f/298.15f+logf((4095.0f-raw)/raw)/3380.0f)-273.15f)*10.0f);
}
static void Status(void)
{
 uint16_t r[4];uint32_t b,a,run,fault,stage,sync,ready,used,done,dp,bp;
 uint32_t p=Lock();
 for(uint32_t k=0;k<4U;k++)r[k]=cb_raw[k];
 b=cb_input_cmp;a=cb_output_cmp;run=cb_running;stage=cb_stage;fault=cb_fault;
 sync=cb_sync;ready=cb_ready;used=cb_start_used;done=cb_done;Unlock(p);
 bp=run&&b>BUCK_DEAD_PWM_COUNTS?((b-BUCK_DEAD_PWM_COUNTS)*1000U+BUCK_PERIOD/2U)/BUCK_PERIOD:0U;
 dp=run&&a>MIX_Q4_SET+BUCK_DEAD_PWM_COUNTS?
    ((a-MIX_Q4_SET-BUCK_DEAD_PWM_COUNTS)*1000U+BUCK_PERIOD/2U)/BUCK_PERIOD:0U;
 {uint32_t vi=Millivolts(r[0]),vo=Millivolts(r[1]),ii=Milliamps(display_raw[0]),io=Milliamps(display_raw[1]);
  int t0=Temperature(display_raw[2]),t1=Temperature(display_raw[3]);
  Log("BUCK run=%lu stage=%lu ref=36000mV skip=0 fault=%u fcode=%lu startUsed=%lu testDone=%lu fw=%s manualStart=1 ready=%lu ctrl=%lu sync=%lu load=%u Vfb=%lumV duty=%lu.%01lu%% cmp=%lu OEN=%03lX light=0\r\n",
      (unsigned long)run,(unsigned long)stage,fault!=0U,(unsigned long)fault,
      (unsigned long)used,(unsigned long)done,BENCH_FW_ID,(unsigned long)ready,
      (unsigned long)(stage==4U&&run),(unsigned long)sync,r[3]>io_arm_raw,
      (unsigned long)vo,(unsigned long)(bp/10U),(unsigned long)(bp%10U),(unsigned long)b,
      (unsigned long)HRTIM1->sCommonRegs.OENR);
  Log("VREF=%lumV Vin=%lu.%02luV Vout=%lu.%02luV Iin=%lu.00mA Iout=%lu.00mA NTC0=%s%d.%dC NTC1=%s%d.%dC\r\n",
      (unsigned long)ol_vdda_mv,(unsigned long)(vi/1000U),(unsigned long)(vi%1000U/10U),
      (unsigned long)(vo/1000U),(unsigned long)(vo%1000U/10U),(unsigned long)ii,(unsigned long)io,
      t0<0?"-":"",abs(t0)/10,abs(t0)%10,t1<0?"-":"",abs(t1)/10,abs(t1)%10);
  Log("BUCKMODE MIXED Q1=%lu.%01lu%% Q2=COMP Q3=%s Q4=%lu.%01lu%% boostTail=%lu Q4max=18%% cmpA=%lu cmpB=%lu refRamp=%lumV entryLoss=%lumV handoffs=%lu pwmMaxCycles=%lu gapMaxCycles=%lu reason=%lu\r\n",
      (unsigned long)(bp/10U),(unsigned long)(bp%10U),sync?"COMP":"DIODE",
      (unsigned long)(dp/10U),(unsigned long)(dp%10U),(unsigned long)(run&&a>Mix_Q4End(150U)),(unsigned long)a,(unsigned long)b,
      (unsigned long)(sync?regulator.ref*1000.0f:0.0f),(unsigned long)(sync?regulator.track_loss*1000.0f:0.0f),(unsigned long)cb_handoff_count,
      (unsigned long)cb_pwm_max,(unsigned long)cb_pwm_gap_max,(unsigned long)cb_pwm_reason);
  Log("BUCK RAW Iin=%u Iout=%u displayIin=%u displayIout=%u NTC0=%u NTC1=%u displayNTC0=%u displayNTC1=%u\r\n",
      r[2],r[3],display_raw[0],display_raw[1],cb_ntc[0],cb_ntc[1],display_raw[2],display_raw[3]);
 }
}
int main(void)
{
 uint32_t next_ntc=0U,next_status=0U,next_ctrl=0U,index=0U;
 Board_GatesOff();HAL_Init();Board_Init();
 HAL_NVIC_SetPriority(HRTIM1_TIMB_IRQn,0U,0U);HAL_NVIC_SetPriority(ADC1_2_IRQn,1U,0U);
 HAL_NVIC_SetPriority(USART1_IRQn,2U,0U);HAL_NVIC_SetPriority(SysTick_IRQn,3U,0U);
 vin_min_raw=RawVoltage(BENCH_VIN_MIN_MV);vin_max_raw=RawVoltage(BENCH_VIN_MAX_MV);
 ov_raw=RawVoltage(BENCH_OVP_MV);oc_raw=RawCurrent(BENCH_OCP_MA);
 start_vo_raw=RawVoltage(1500U);start_ii_raw=RawCurrent(200U);
 sync_start_raw=RawVoltage(33600U);sync_hold_raw=RawVoltage(33450U);
 sync_drop_raw=RawVoltage(31500U);async_ov_raw=RawVoltage(37000U);
 io_arm_raw=RawCurrent(3200U);io_drop_raw=RawCurrent(2900U);io_max_raw=RawCurrent(4500U);
 for(uint32_t k=0;k<2U;k++){cb_ntc[k]=Board_ReadNtc(k);ntc_time[k]=HAL_GetTick();display_raw[k+2U]=FilterDisplay(&filters[k+2U],cb_ntc[k]);}
 main_last=DWT->CYCCNT;Board_StartSampling();
 if(HAL_UART_Receive_IT(&ol_uart,&rx,1U)!=HAL_OK)Board_FatalOff();
 Log("TEST fw=%s BOOT OFF; HUMAN START; 36V36V MIXED; 10ohm only; both150kHz DT120ns OVP39V OCP5.5A\r\n",BENCH_FW_ID);
 for(;;){
  uint32_t ms=HAL_GetTick();main_last=DWT->CYCCNT;
  if((int32_t)(ms-next_ctrl)>=0){
   next_ctrl=ms+1U;
   if(cb_samples){display_raw[0]=FilterDisplay(&filters[0],cb_raw[2]);display_raw[1]=FilterDisplay(&filters[1],cb_raw[3]);}
   Control(ms);
  }
  if(!cb_start_used&&!cb_fault&&ms>=200U&&cb_samples>=1000U){
   uint32_t p=Lock();cb_ready=Board_TimersAligned()&&DWT->CYCCNT-adc_last<BENCH_ADC_TIMEOUT;Unlock(p);
  }
  if((int32_t)(ms-next_ntc)>=0){
   uint16_t value=Board_ReadNtc(index);cb_ntc[index]=value;ntc_time[index]=ms;
   if(cb_running&&(value<=BENCH_NTC_MIN||value>=BENCH_NTC_MAX))Stop(F_TEMP);
   display_raw[index+2U]=FilterDisplay(&filters[index+2U],value);index^=1U;next_ntc=ms+10U;
  }
  if(start_pending)Start();
  if(stop_ack&&Log("CMD STOP ACCEPT; outputs OFF\r\n"))stop_ack=0U;
  if(estop_ack&&Log("CMD ESTOP LATCHED; outputs OFF; reset required\r\n"))estop_ack=0U;
  if(reject_ack&&Log("CMD START REJECT locked=1\r\n"))reject_ack=0U;
  if(done_ack&&Log("TEST DONE fw=%s fault=%lu OEN=%03lX startUsed=1\r\n",BENCH_FW_ID,(unsigned long)cb_fault,(unsigned long)HRTIM1->sCommonRegs.OENR))done_ack=0U;
  if((int32_t)(ms-next_status)>=0){next_status=ms+250U;Status();}
  if(trace_dump&&!cb_running){
   uint32_t count=trace_count<1024U?trace_count:1024U;
   if(trace_read<count){
    const volatile Trace *t=&trace[(trace_count-count+trace_read)&1023U];
    if(Log("BUCKTRACE,%lu,%lu,%u,%u,%u,%u,%u,%u,%u\r\n",(unsigned long)trace_read,
     (unsigned long)t->cycles,t->vin,t->vout,t->iin,t->iout,t->b,t->a,t->stage))++trace_read;
   }else if(Log("BUCKTRACE END samples=%lu clockHz=%u ADC=%u\r\n",(unsigned long)count,OL_CLOCK_HZ,BUCK_PWM_HZ/3U))trace_dump=0U;
  }
 }
}
