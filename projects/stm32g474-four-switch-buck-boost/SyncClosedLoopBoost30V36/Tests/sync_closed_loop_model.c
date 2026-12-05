#include "boost_pattern.h"
#include "boost_voltage.h"
#include <stdio.h>

typedef struct {
 double current, voltage, max_voltage, peak, sync_min, capacitance, elapsed, min_sync_at;
 double ideal_adc_peak,ideal_adc_peak_ms;
 unsigned enabled, qualified, fault, sync_count;
} Plant;

/* Piecewise switched LC model. Allows signed inductor current during
 * synchronous conduction. Omits real ADC delay, layout and driver parasitics. */
static void step(Plant *m,double input,double load,double inductance,double seconds,
                 int q1,int q2,int q3,int q4)
{
 double left,right,di,ic;
 int output_path;
 left=q1?input-.010*m->current:q2?-.005*m->current:
       m->current>=0?-.8:input+.8;
 output_path=q3||(!q4&&m->current>=0);
 right=q3?m->voltage+.01*m->current:q4?.01*m->current:
       output_path?m->voltage+.8:-.8;
 di=(left-right-.015*m->current)/inductance;
 if(!q3&&!q4&&m->current>=0&&m->current+di*seconds<0)
  di=-m->current/seconds;
 if(!q3&&!q4&&m->current<=0&&m->current+di*seconds<0)
  di=-m->current/seconds;
 ic=(output_path?m->current+di*seconds*.5:0)-m->voltage/load;
 m->current+=di*seconds;
 if(m->current < 1e-9 && m->current > -1e-9)m->current=0;
 m->voltage+=ic*seconds/m->capacitance;
 if(m->current>m->peak)m->peak=m->current;
 if(m->voltage>m->max_voltage)m->max_voltage=m->voltage;
 m->elapsed+=seconds;
 if(m->enabled&&m->current<m->sync_min){m->sync_min=m->current;m->min_sync_at=m->elapsed;}
 if(!m->fault && m->voltage>=39){m->fault=3;m->enabled=0;}
}

static void period(Plant *m,double vin,double r,double inductance,unsigned a,unsigned b,
                   unsigned armed,unsigned output_period)
{
 double phase=0;
 const unsigned input_ratio=OL_PWM_HZ/BOOST_INPUT_PWM_HZ;
 const int input_offset=(int)((output_period%input_ratio)*OL_PERIOD);
 const int input_dead=(int)(BOOST_INPUT_DEAD_COUNTS*input_ratio)-input_offset;
 const int input_fall=(int)(b*input_ratio)-input_offset;
 /* Rank 3, four oversamples. The trigger is at +1.25 us of Timer B,
  * with 12.5 sample + 12.5 conversion clocks at 42.5 MHz.
  * This estimates switched-path current only. The real sense amplifier
  * and input bypass capacitance are not represented here. */
 const unsigned adc_edges[]={6800,10000,13200,16400};
 const unsigned adc_period=(output_period%input_ratio)==1U;
 double adc_sum=0;
 const int edges[]={BOOST_DEAD_PWM_COUNTS,input_dead,input_fall,input_fall+BOOST_DEAD_PWM_COUNTS,
                    (int)a,(int)(a+BOOST_DEAD_PWM_COUNTS),OL_PERIOD};
 while(phase<OL_PERIOD){
  double next=phase+544.0;
  int q1=!m->fault&&b&&phase>=input_dead&&phase<input_fall;
  int q2=!m->fault&&(!b||phase>=input_fall+BOOST_DEAD_PWM_COUNTS);
  int q3=!m->fault&&m->enabled&&phase>=BOOST_DEAD_PWM_COUNTS&&phase<a;
  int q4=!m->fault&&armed&&phase>=a+BOOST_DEAD_PWM_COUNTS;
  for(unsigned j=0;j<sizeof(edges)/sizeof(edges[0]);j++)
   if(edges[j]>phase&&edges[j]<next)next=edges[j];
  if(adc_period)for(unsigned j=0;j<4;j++)
   if(adc_edges[j]>phase && adc_edges[j]<next)next=adc_edges[j];
  step(m,vin,r,inductance,(next-phase)/(OL_PERIOD*(double)OL_PWM_HZ),q1,q2,q3,q4);
  if(adc_period && q1 && m->current>0)
   for(unsigned j=0;j<4;j++)if(next==adc_edges[j])adc_sum+=m->current;
  phase=next;
 }
 if(adc_sum*.25>m->ideal_adc_peak){
  m->ideal_adc_peak=adc_sum*.25;m->ideal_adc_peak_ms=m->elapsed*1000;
 }
}

enum { LOADED, NO_LOAD, UNLOAD, STEP_10_TO_20 };
static int run(double vin,double input_scale,double inductance,double cap,
               unsigned scenario,double load_ohm)
{
 Plant sim={0};
 BoostPattern pattern;
 BoostVoltage voltage={0};
 unsigned a=OL_PERIOD,b=0,armed=0,arm_period=0,stop_period=0,control=0,seeded=0;
 const unsigned remove_at=2000001U,end=2240000U;
 double handoff_v=0,loaded_v=0,step_peak=0;
 sim.capacitance=cap;sim.sync_min=100;
 Boost_Reset(&pattern);
 for(unsigned n=0;n<end;n++){
  double resistance=(scenario==NO_LOAD || (scenario==UNLOAD && n>=remove_at))?100000:load_ohm;
  if(scenario==STEP_10_TO_20 && n>=remove_at)resistance=20;
  unsigned mv=(unsigned)(sim.voltage*1000),ma=(unsigned)(sim.voltage/resistance*1000);
  if(n==remove_at)loaded_v=sim.voltage;
  Boost_Tick(&pattern);
  if(sim.enabled && a==BOOST_OUTPUT_RUN_COMPARE)control=1;
  if(n%4==0 && !sim.fault){
   if(sim.enabled && (ma<BOOST_SYNC_DROP_IOUT_MA || mv<BOOST_SYNC_DROP_VOUT_MV)){
    sim.enabled=control=0;sim.fault=17;stop_period=n;
   }else if(!sim.enabled && pattern.stage==BOOST_HOLD && armed &&
            mv>=BOOST_SYNC_ARM_VOUT_MV && mv<=BOOST_SYNC_ARM_VOUT_MAX_MV &&
            ma>=BOOST_SYNC_ARM_IOUT_MA && a==BOOST_OUTPUT_DIODE_COMPARE){
    if(sim.qualified<BOOST_SYNC_QUALIFY_SAMPLES)++sim.qualified;
   }else if(!sim.enabled)sim.qualified=0;
  }
  if(!sim.fault && !sim.enabled && sim.qualified==BOOST_SYNC_QUALIFY_SAMPLES &&
     n%(OL_PWM_HZ/BOOST_INPUT_PWM_HZ)==1U){
   sim.enabled=1;++sim.sync_count;arm_period=n;handoff_v=sim.voltage;
   pattern.output_permille=BOOST_OUTPUT_RUN_PERMILLE;
  }
  if(n%200==0 && control && !sim.fault){
   if(!seeded){
    BoostVoltage_Track(&voltage,pattern.output_permille,mv);seeded=1;
   }else pattern.output_permille=BoostVoltage_Update(&voltage,mv);
  }
  period(&sim,vin*input_scale,resistance,inductance,a,b,armed,n);
  if(n>=remove_at && sim.voltage>step_peak)step_peak=sim.voltage;
  if(n!=arm_period || !sim.enabled)a=Boost_OutputCompare(&pattern);
  if((n+1U)%(OL_PWM_HZ/BOOST_INPUT_PWM_HZ)==0)b=Boost_InputCompare(&pattern);
  if(pattern.arm_wait && --pattern.arm_wait==0)armed=1;
 }
 printf("case=%u load=%.0fohm Vin=%.2f scale=%.3f L=%.0fuH C=%.0fuF V=%.3f peakV=%.3f "
        "ILpeak=%.3f idealAdcPeak=%.3f minSyncIL=%.3f sync=%u loop=%u armV=%.3f fault=%u "
        "VbeforeStep=%.3f stepPeak=%.3f stopUs=%.0f duty=%u\n",
        scenario,load_ohm,vin,input_scale,inductance*1e6,cap*1e6,sim.voltage,sim.max_voltage,
        sim.peak,sim.ideal_adc_peak,sim.sync_count?sim.sync_min:0,sim.sync_count,control,handoff_v,sim.fault,loaded_v,step_peak,
        stop_period>=remove_at?(stop_period-remove_at)*5.0:0,pattern.output_permille);
 if(scenario==NO_LOAD)return sim.sync_count!=0||sim.fault!=3;
 if(sim.sync_count!=1||sim.sync_min<-.05||sim.ideal_adc_peak*1000>=BENCH_OCP_MA)return 1;
 if(scenario==UNLOAD || scenario==STEP_10_TO_20)return sim.fault!=17||sim.max_voltage>=39;
 return sim.fault||!control||sim.voltage<35.8||sim.voltage>36.25;
}

int main(void)
{
 int fail=0;
 const double load=10;
 fail|=run(29.79,.973,15e-6,901e-6,LOADED,load);
 fail|=run(29.5,.973,15e-6,901e-6,LOADED,load);
 fail|=run(30.5,1,15e-6,901e-6,LOADED,load);
 fail|=run(30,1,15e-6,901e-6,LOADED,load);
 fail|=run(30,1,22e-6,901e-6,LOADED,load);
 fail|=run(30,1,15e-6,901e-6,NO_LOAD,load);
 fail|=run(30.5,1,15e-6,901e-6,UNLOAD,load);
 fail|=run(30.5,1,15e-6,450e-6,UNLOAD,load);
 fail|=run(29.79,.973,15e-6,901e-6,STEP_10_TO_20,10);
 return fail;
}

