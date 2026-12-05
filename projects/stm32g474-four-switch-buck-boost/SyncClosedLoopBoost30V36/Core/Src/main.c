#include "board.h"
#include "boost_pattern.h"
#include "boost_voltage.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

enum { F_TEMP=1,F_OC=2,F_OV=3,F_VIN=4,F_ADC=5,F_STOP=9,F_PREFLIGHT=10,F_MAIN=13,F_Q3=14,F_PWM=16,F_SYNC_LOAD=17 };
volatile uint32_t cb_running,cb_fault,cb_start_used,cb_done,cb_ready;
volatile uint32_t cb_samples,cb_pwm_count,cb_pwm_max,cb_pwm_gap_max,cb_pwm_reason;
volatile uint32_t cb_input_cmp,cb_output_cmp,cb_q4_armed;
volatile uint32_t cb_sync,cb_control;
static volatile uint32_t sync_pending,sync_samples;
static uint16_t sync_vout_min_raw,sync_vout_max_raw;
static uint16_t sync_vout_drop_raw,sync_iout_arm_raw,sync_iout_drop_raw;
volatile uint32_t cb_entry_phase_max,cb_publish_phase_max,cb_fault_entry_phase,cb_fault_elapsed;
volatile uint16_t cb_raw[4],cb_ntc[2];
typedef struct {uint32_t cycles;uint16_t vin,vout,iin,iout,input_cmp,output_cmp,stage;} Trace;
volatile Trace cb_trace[1024];
volatile uint32_t cb_trace_count,cb_trace_frozen;
static volatile BoostPattern pattern;
static BoostVoltage voltage;
static uint32_t voltage_seeded;
static volatile uint32_t adc_last,main_last,pwm_last;
static volatile uint32_t start_pending,arm_pending,stop_ack,estop_ack,reject_ack,done_ack;
static uint32_t ntc_time[2],trace_read,trace_dump;
/* Display only: median of three 1ms snapshots, then 1/8 IIR (~8ms).
 * ADC callback and all safety checks continue to use cb_raw directly. */
typedef struct {uint16_t a,b;int32_t q8;uint32_t initialized;} CurrentDisplayFilter;
static CurrentDisplayFilter display_iin,display_iout;
static uint16_t FilterDisplay(CurrentDisplayFilter *f,uint16_t sample)
{
 uint16_t median;
 if(!f->initialized){f->a=f->b=sample;f->q8=(int32_t)sample*256;f->initialized=1U;return sample;}
 median=sample>f->a?(f->a>f->b?f->a:(sample>f->b?f->b:sample)):
   (sample>f->b?sample:(f->a>f->b?f->b:f->a));
 f->b=f->a;f->a=sample;f->q8+=((int32_t)median*256-f->q8)/8;
 return(uint16_t)((f->q8+128)/256);
}
static uint16_t display_iin_raw,display_iout_raw;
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
 cb_running=0U;start_pending=arm_pending=sync_pending=0U;Board_GatesOff();cb_sync=cb_control=0U;
 HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CMP1xR=0U;
 HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].CMP1xR=OL_PERIOD;
 cb_input_cmp=0U;cb_output_cmp=OL_PERIOD;cb_q4_armed=0U;
 cb_ready=0U;cb_start_used=cb_done=1U;
 if(code&&!cb_fault)cb_fault=code;
 cb_trace_frozen=1U;done_ack=1U;
}
static void Stop(uint32_t code){uint32_t p=Lock();StopLocked(code);Unlock(p);}

static uint32_t SyncCanArm(void)
{
 return cb_raw[0]>=vin_min_raw && cb_raw[0]<=vin_max_raw &&
        cb_raw[1]>=sync_vout_min_raw && cb_raw[1]<=sync_vout_max_raw &&
        cb_raw[3]>=sync_iout_arm_raw && cb_output_cmp==BOOST_OUTPUT_DIODE_COMPARE;
}

/* Timer A publishes preloads and enables channels at the output period boundary.
 * The ADC qualifies Q3 and shuts down all four channels on a trip. */
void HRTIM1_TIMA_IRQHandler(void)
{
 uint32_t entry=DWT->CYCCNT,gap,entry_phase;
 if(!(HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].TIMxISR&HRTIM_TIMISR_REP))return;
 /* Sample CPU time first: the elapsed estimate conservatively includes
  * the subsequent counter-read latency rather than under-counting it. */
 entry=DWT->CYCCNT;
 entry_phase=HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].CNTxR;
 if(entry_phase>cb_entry_phase_max)cb_entry_phase_max=entry_phase;
 HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].TIMxICR=HRTIM_TIMICR_REPC;
 ++cb_pwm_count;gap=entry-pwm_last;
 if(pwm_last&&gap>cb_pwm_gap_max)cb_pwm_gap_max=gap;pwm_last=entry;
 if(arm_pending){
  uint32_t p=Lock();arm_pending=0U;
  if(gap>BENCH_PWM_PERIOD_CYCLES*3U/2U){cb_pwm_reason=1U;StopLocked(F_PWM);}
  else if(!Boost_CanPublish(entry_phase,DWT->CYCCNT-entry)){
   cb_pwm_reason=2U;cb_fault_entry_phase=entry_phase;cb_fault_elapsed=DWT->CYCCNT-entry;StopLocked(F_PWM);
  }
  else if(entry-adc_last>BENCH_ADC_TIMEOUT)StopLocked(F_ADC);
  else if((GPIOA->IDR&GPIO_PIN_9)||(HRTIM1->sCommonRegs.OENR&HRTIM_OUTPUT_TA2))StopLocked(F_Q3);
  else{Boost_Reset(&pattern);main_last=entry;Board_ArmZero();cb_running=1U;cb_ready=0U;}
  Unlock(p);
  /* This period only arms CMP=0 (Q2 precharge). Its real elapsed time is
   * still checked below. Do not also execute the normal ramp/publish path
   * here: v2 combined both and took509cycles against the500cycle budget. */
  goto finished;
 }
 if(cb_running){
  if(gap>BENCH_PWM_PERIOD_CYCLES*3U/2U){cb_pwm_reason=1U;StopLocked(F_PWM);}
  else if(entry-adc_last>BENCH_ADC_TIMEOUT)StopLocked(F_ADC);
  else if(entry-main_last>BENCH_MAIN_TIMEOUT)StopLocked(F_MAIN);
  else if((!cb_sync&&(GPIOA->IDR&GPIO_PIN_9)) ||
          (((HRTIM1->sCommonRegs.OENR&HRTIM_OUTPUT_TA2)!=0U)!=(cb_sync!=0U)))StopLocked(F_Q3);
 }
 if(cb_running&&!cb_fault){
  uint32_t a,b,previous_a=cb_output_cmp,previous_b=cb_input_cmp;
  /* Take feedback only after the 24% synchronous preload has transferred. */
  if(cb_sync && !cb_control && previous_a==BOOST_OUTPUT_RUN_COMPARE)cb_control=1U;
  if(sync_pending){
   uint32_t p=Lock();
   if(!SyncCanArm())sync_pending=sync_samples=0U;
   else if(Board_TryArmSync(cb_output_cmp)){
    /* Fixed operating commands for diode and synchronous conduction. */
    pattern.output_permille=BOOST_OUTPUT_RUN_PERMILLE;
    cb_sync=1U;sync_pending=0U;
   }
   Unlock(p);
   goto finished;
  }
  if(pattern.stage!=BOOST_HOLD)Boost_Tick(&pattern);
  if(pattern.arm_wait && --pattern.arm_wait==0U){
   uint32_t p=Lock();
   Board_ArmBoost();cb_q4_armed=1U;
   Unlock(p);
   goto finished;
  }
  a=Boost_OutputCompare(&pattern);
  b=pattern.stage==BOOST_HOLD?previous_b:Boost_InputCompare(&pattern);
  if(a==previous_a && b==previous_b)goto finished;
  if(b>BOOST_INPUT_MAX_COMPARE ||
     a<BOOST_OUTPUT_MIN_COMPARE || a>OL_PERIOD){StopLocked(F_PWM);}
  else if(!Boost_CanPublish(entry_phase,DWT->CYCCNT-entry)){
   cb_pwm_reason=2U;cb_fault_entry_phase=entry_phase;cb_fault_elapsed=DWT->CYCCNT-entry;StopLocked(F_PWM);
  }else{
   uint32_t publish_phase=entry_phase+(DWT->CYCCNT-entry)*BOOST_COUNTER_PER_CPU_CYCLE;
   if(publish_phase>cb_publish_phase_max)cb_publish_phase_max=publish_phase;
   if(b!=previous_b){
    HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CMP1xR=b;
    cb_input_cmp=b;
   }
   if(a!=previous_a){
    HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].CMP1xR=a;
    cb_output_cmp=a;
   }
  }
 }
finished:
 {uint32_t elapsed=DWT->CYCCNT-entry;if(elapsed>cb_pwm_max)cb_pwm_max=elapsed;
  if(cb_running&&elapsed>BENCH_PWM_BUDGET_CYCLES){
   cb_pwm_reason=4U;cb_fault_entry_phase=entry_phase;cb_fault_elapsed=elapsed;StopLocked(F_PWM);
  }}
}
void HAL_ADCEx_InjectedConvCpltCallback(ADC_HandleTypeDef *adc)
{
 uint32_t now=DWT->CYCCNT;
 if(adc!=&ol_adc1)return;
 cb_raw[0]=(uint16_t)ADC1->JDR1;cb_raw[1]=(uint16_t)ADC1->JDR2;
 cb_raw[2]=(uint16_t)ADC1->JDR3;cb_raw[3]=(uint16_t)ADC1->JDR4;
 adc_last=now;++cb_samples;
 if(!cb_running)return;
 if(!cb_trace_frozen){
  uint32_t n=cb_trace_count&1023U;
  cb_trace[n].cycles=now;cb_trace[n].vin=cb_raw[0];cb_trace[n].vout=cb_raw[1];
  cb_trace[n].iin=cb_raw[2];cb_trace[n].iout=cb_raw[3];
  cb_trace[n].input_cmp=(uint16_t)cb_input_cmp;cb_trace[n].output_cmp=(uint16_t)cb_output_cmp;
  cb_trace[n].stage=(uint16_t)pattern.stage;__DMB();++cb_trace_count;
 }
 if(cb_raw[1]>=ov_raw){Stop(F_OV);return;}
 if(cb_raw[2]>=oc_raw){Stop(F_OC);return;}
 if(cb_raw[0]<vin_min_raw||cb_raw[0]>vin_max_raw){Stop(F_VIN);return;}
 if(cb_sync){
  if(cb_raw[3]<sync_iout_drop_raw || cb_raw[1]<sync_vout_drop_raw)Stop(F_SYNC_LOAD);
 }else if(pattern.stage==BOOST_HOLD && cb_q4_armed && SyncCanArm()){
  if(sync_samples<BOOST_SYNC_QUALIFY_SAMPLES && ++sync_samples==BOOST_SYNC_QUALIFY_SAMPLES)
   sync_pending=1U;
 }else{
  sync_pending=sync_samples=0U;
 }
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
 cb_input_cmp=0U;cb_output_cmp=OL_PERIOD;cb_trace_count=cb_trace_frozen=0U;
 cb_sync=cb_control=sync_pending=sync_samples=0U;
 voltage_seeded=0U;
 cb_q4_armed=0U;cb_ready=0U;arm_pending=1U;
 Unlock(p);Log("CMD START ACCEPT fw=%s BOOST voltageLoop=1 timedStop=0 manualStart=1\r\n",BENCH_FW_ID);
}
static int Temperature(uint16_t raw)
{
 if(raw==0U||raw>=4095U)return-9999;
 return(int)((1.0f/(1.0f/298.15f+logf((4095.0f-raw)/raw)/3380.0f)-273.15f)*10.0f);
}
static void Status(void)
{
 uint16_t a[4],n[2];uint32_t running,fault,used,done,ready,stage,di,db,bcmp,acmp,sync,control,p=Lock();
 for(uint32_t k=0;k<4;++k)a[k]=cb_raw[k];n[0]=cb_ntc[0];n[1]=cb_ntc[1];
 running=cb_running;fault=cb_fault;used=cb_start_used;done=cb_done;ready=cb_ready;
 stage=pattern.stage;di=running?pattern.input_permille:0U;db=running?pattern.output_permille:0U;
 bcmp=cb_input_cmp;acmp=cb_output_cmp;sync=cb_sync;control=cb_control;Unlock(p);
 {uint32_t vi=Millivolts(a[0]),vo=Millivolts(a[1]),ii=(uint32_t)display_iin_raw*ol_vdda_mv*10U/4095U;
  uint32_t io=(uint32_t)display_iout_raw*ol_vdda_mv*10U/4095U;int t0=Temperature(n[0]),t1=Temperature(n[1]);
  Log("BUCK run=%lu stage=%lu ref=36000mV skip=0 fault=%lu fcode=%lu startUsed=%lu testDone=%lu fw=%s manualStart=1 ready=%lu ctrl=%lu load=%u Vfb=%lumV duty=%lu.%01lu%% cmp=%lu OEN=%03lX\r\n",
   (unsigned long)running,(unsigned long)stage,(unsigned long)(fault!=0U),(unsigned long)fault,
   (unsigned long)used,(unsigned long)done,BENCH_FW_ID,(unsigned long)ready,(unsigned long)control,a[3]>20U,
   (unsigned long)vo,(unsigned long)(db/10U),(unsigned long)(db%10U),(unsigned long)acmp,(unsigned long)HRTIM1->sCommonRegs.OENR);
  Log("VREF=%lumV Vin=%lu.%02luV Vout=%lu.%02luV Iin=%lu.00mA Iout=%lu.00mA NTC0=%s%d.%dC NTC1=%s%d.%dC\r\n",
   (unsigned long)ol_vdda_mv,(unsigned long)(vi/1000U),(unsigned long)(vi%1000U/10U),
   (unsigned long)(vo/1000U),(unsigned long)(vo%1000U/10U),(unsigned long)ii,(unsigned long)io,
   t0<0?"-":"",abs(t0)/10,abs(t0)%10,t1<0?"-":"",abs(t1)/10,abs(t1)%10);
  Log("BOOST voltageLoop=%lu Q1=%lu.%01lu%% Q2=COMP Q3=%s Q4=%lu.%01lu%% cmpB=%lu cmpA=%lu pwmMaxCycles=%lu gapMaxCycles=%lu samples=%lu timedStop=0 reason=%lu\r\n",
   (unsigned long)control,
   (unsigned long)(di/10U),(unsigned long)(di%10U),sync?"COMP":"OFF",(unsigned long)(db/10U),(unsigned long)(db%10U),
   (unsigned long)bcmp,(unsigned long)acmp,(unsigned long)cb_pwm_max,(unsigned long)cb_pwm_gap_max,
   (unsigned long)cb_samples,(unsigned long)cb_pwm_reason);
  if(control)Log("BOOSTCTRL ref=36000mV filtered=%lumV integralQ10=%ld dutyMax=28.0%%\r\n",
   (unsigned long)voltage.filtered_mv,(long)voltage.integral_q10);
  Log("BOOST TIMING entryMax=%lu publishMax=%lu publishDeadline=%u faultEntry=%lu faultElapsed=%lu\r\n",
   (unsigned long)cb_entry_phase_max,(unsigned long)cb_publish_phase_max,OL_PERIOD-BOOST_PUBLISH_MARGIN_COUNTS,
   (unsigned long)cb_fault_entry_phase,(unsigned long)cb_fault_elapsed);
  Log("BOOST RAW Iin=%u Iout=%u displayIin=%u displayIout=%u sampleMs=1 median=3 iir=8\r\n",a[2],a[3],display_iin_raw,display_iout_raw);
 }
}
static void ControlVoltage(void)
{
 uint32_t p=Lock();
 uint32_t active=cb_running && !cb_fault && cb_control;
 uint16_t raw=cb_raw[1];
 uint32_t duty=pattern.output_permille;
 Unlock(p);
 if(!active)return;

 BoostVoltage next=voltage;
 uint32_t mv=Millivolts(raw);
 if(!voltage_seeded)BoostVoltage_Track(&next,duty,mv);
 else duty=BoostVoltage_Update(&next,mv);

 p=Lock();
 active=cb_running && !cb_fault && cb_control;
 if(active)pattern.output_permille=duty;
 Unlock(p);
 if(active){voltage=next;voltage_seeded=1U;}
}

int main(void)
{
 uint32_t next_ntc=0U,next_status=0U,next_display=0U,next_control=0U,index=0U;
 Board_GatesOff();HAL_Init();Board_Init();
 HAL_NVIC_SetPriority(HRTIM1_TIMA_IRQn,0U,0U);HAL_NVIC_SetPriority(ADC1_2_IRQn,1U,0U);
 HAL_NVIC_SetPriority(USART1_IRQn,2U,0U);HAL_NVIC_SetPriority(SysTick_IRQn,3U,0U);
 vin_min_raw=RawVoltage(BENCH_VIN_MIN_MV);vin_max_raw=RawVoltage(BENCH_VIN_MAX_MV);
 ov_raw=RawVoltage(BENCH_OVP_MV);oc_raw=RawCurrent(BENCH_OCP_MA);
 sync_vout_min_raw=RawVoltage(BOOST_SYNC_ARM_VOUT_MV);
 sync_vout_max_raw=RawVoltage(BOOST_SYNC_ARM_VOUT_MAX_MV);
 sync_vout_drop_raw=RawVoltage(BOOST_SYNC_DROP_VOUT_MV);
 sync_iout_arm_raw=RawCurrent(BOOST_SYNC_ARM_IOUT_MA);sync_iout_drop_raw=RawCurrent(BOOST_SYNC_DROP_IOUT_MA);
 start_vout_raw=RawVoltage(1500U);start_iin_raw=(uint16_t)((200U*4095U)/(ol_vdda_mv*10U));
 for(uint32_t k=0;k<2;++k){cb_ntc[k]=Board_ReadNtc(k);ntc_time[k]=HAL_GetTick();}
 cb_output_cmp=OL_PERIOD;main_last=DWT->CYCCNT;Board_StartSampling();
 if(HAL_UART_Receive_IT(&ol_uart,&rx,1U)!=HAL_OK)Board_FatalOff();
 Log("=== G474 FSBB boot: USART1 PC4(TX)/PC5(RX) 115200 8N1 ===\r\nTEST fw=%s BOOT OFF; HUMAN START once; SYNC BOOST VOLTAGE CLOSED LOOP Vin=29.5..30.5V Q1=94percent inputHz=50000 outputHz=200000 Q4max=28percent Q3=LOAD_QUALIFIED OVP=39V OCPmA=8000 deadtimeNs=120 timedStop=0\r\n",BENCH_FW_ID);
 for(;;){
  uint32_t ms=HAL_GetTick();main_last=DWT->CYCCNT;
  if(cb_samples&&(int32_t)(ms-next_display)>=0){
   uint16_t iin,iout;uint32_t p=Lock();iin=cb_raw[2];iout=cb_raw[3];Unlock(p);
   display_iin_raw=FilterDisplay(&display_iin,iin);display_iout_raw=FilterDisplay(&display_iout,iout);
   next_display=ms+1U;
  }
  if((int32_t)(ms-next_control)>=0){next_control=ms+1U;ControlVoltage();}
  if(!cb_start_used&&!cb_fault&&ms>=200U&&cb_samples>=1000U){
   uint32_t p=Lock();cb_ready=(cb_pwm_max<=BENCH_PWM_BUDGET_CYCLES&&
    cb_pwm_gap_max<=BENCH_PWM_PERIOD_CYCLES*3U/2U&&DWT->CYCCNT-adc_last<BENCH_ADC_TIMEOUT);Unlock(p);
  }
  if((int32_t)(ms-next_ntc)>=0){
   uint16_t value=Board_ReadNtc(index);cb_ntc[index]=value;ntc_time[index]=ms;
   index^=1U;next_ntc=ms+10U;
   if(cb_running&&(value<=BENCH_NTC_MIN||value>=BENCH_NTC_MAX))Stop(F_TEMP);
  }
  if(start_pending)Start();
  if(stop_ack&&Log("CMD STOP ACCEPT; outputs OFF\r\n"))stop_ack=0U;
  if(estop_ack&&Log("CMD ESTOP LATCHED; outputs OFF; reset required\r\n"))estop_ack=0U;
  if(reject_ack&&Log("CMD START REJECT locked=1\r\n"))reject_ack=0U;
  if(done_ack&&Log("TEST DONE fw=%s fault=%lu OEN=%03lX startUsed=1\r\n",BENCH_FW_ID,
      (unsigned long)cb_fault,(unsigned long)HRTIM1->sCommonRegs.OENR))done_ack=0U;
  if((int32_t)(ms-next_status)>=0){next_status=ms+250U;Status();}
  if(trace_dump&&!cb_running){
   uint32_t total=cb_trace_count,count=total<1024U?total:1024U;
   if(trace_read<count){
    const volatile Trace *t=&cb_trace[(total-count+trace_read)&1023U];
    if(Log("BOOSTTRACE,%lu,%lu,%u,%u,%u,%u,%u,%u,%u\r\n",(unsigned long)trace_read,
     (unsigned long)t->cycles,t->vin,t->vout,t->iin,t->iout,t->input_cmp,t->output_cmp,t->stage))++trace_read;
   }else if(Log("BOOSTTRACE END samples=%lu clockHz=170000000 ADC=50000\r\n",(unsigned long)count))trace_dump=0U;
  }
 }
}
