#define FINE_LOOP 1
#include "buck_pattern.h"
#include "buck_voltage.h"
#include "display_filter.h"
#include <stdio.h>
#include <math.h>
#ifdef FINE_LOOP
#include "buck_voltage_fine.h"
#endif

typedef struct {
 double vin,high_side_drop,resistance,l,c,i,v,peak_v,peak_i,min_sync,after_peak,adc_peak;
 double adc_iin[4];
 double refresh_i_sum;
 unsigned sync,armed,fault,qualify,seeded,refresh_samples,q4_previous;
 unsigned pending,precharge_frames,refresh_pulses,arm_pulses,arm_count,disarm_count,sync_qualified_pulses;
} Plant;

static void plant_step(Plant *m,double dt,int q1,int q2,int q3,int q4)
{
 const double vl=q1?m->vin-m->high_side_drop-.010*m->i:q2?-.005*m->i:(m->i>=0?-.85:m->vin+.85);
 const int output_path=q3||(!q4 && m->i>=0);
 const double vr=q3?m->v+.010*m->i:q4?.008*m->i:(output_path?m->v+.85:-.85);
 double next=m->i+(vl-vr-.015*m->i)*dt/m->l;
 /* Body-diode rectification has a zero-current interval. Synchronous Q3
  * uses the signed current so reverse-current excursions stay visible. */
 if(!q3&&!q4 && m->i>=0 && next<0)next=0;
 m->v+=((output_path?(m->i+next)*.5:0)-m->v/m->resistance)*dt/m->c;
 m->i=next;
 if(m->v>m->peak_v)m->peak_v=m->v;
 if(m->i>m->peak_i)m->peak_i=m->i;
 if(m->sync && m->i<m->min_sync)m->min_sync=m->i;
 if(!m->fault && m->v>=BENCH_OVP_MV/1000.0){m->fault=3;m->sync=0;}
}

static void period(Plant *m,unsigned tick,unsigned cmp,int skew)
{
 double phase=0;
 const int base=(int)((tick%BUCK_INPUTS_PER_REFRESH)*BUCK_PERIOD)+skew;
 /* Rank 3 aperture centers from the trigger: two four-sample ranks
  * already completed. Each 25 ADC clocks is 1600 PWM counts. Track
  * samples across the PWM boundary and evaluate every trigger phase. */
 const unsigned adc_first=BUCK_INPUT_ADC_COMPARE+8U*1600U+400U;
 const unsigned adc_edges[]={adc_first%BUCK_PERIOD,(adc_first+1600U)%BUCK_PERIOD,
                            (adc_first+3200U)%BUCK_PERIOD,(adc_first+4800U)%BUCK_PERIOD};
 const int local_edges[]={BUCK_DEAD_PWM_COUNTS,(int)cmp,(int)(cmp+BUCK_DEAD_PWM_COUNTS),BUCK_PERIOD};
 const int edges_a[]={0,BUCK_REFRESH_COMPARE,BUCK_REFRESH_COMPARE+BUCK_DEAD_PWM_COUNTS,
                      BUCK_REFRESH_OFF_COMPARE,BUCK_REFRESH_OFF_COMPARE+BUCK_DEAD_PWM_COUNTS,BUCK_REFRESH_PERIOD};
 while(phase<BUCK_PERIOD){
  double next=phase+544;
  double ap=phase+base;
  if(ap<0)ap+=BUCK_REFRESH_PERIOD;
  if(ap>=BUCK_REFRESH_PERIOD)ap-=BUCK_REFRESH_PERIOD;
  const int q1=!m->fault && cmp && phase>=BUCK_DEAD_PWM_COUNTS && phase<cmp;
  const int q2=!m->fault && (!cmp || phase>=cmp+BUCK_DEAD_PWM_COUNTS);
  const int q3=!m->fault && m->sync && (ap<BUCK_REFRESH_COMPARE || ap>=BUCK_REFRESH_OFF_COMPARE+BUCK_DEAD_PWM_COUNTS);
  const int q4=!m->fault && m->armed && ap>=BUCK_REFRESH_COMPARE+BUCK_DEAD_PWM_COUNTS && ap<BUCK_REFRESH_OFF_COMPARE;
  if((q1&&q2)||(q3&&q4)||(q1&&q4)){m->fault=16;m->sync=0;return;}
  if(q4&&!m->q4_previous)++m->refresh_pulses;
  if(q4&&!m->q4_previous&&tick>=15U*BUCK_PWM_HZ/2U&&tick<8U*BUCK_PWM_HZ){
   m->refresh_i_sum+=m->i;++m->refresh_samples;
  }
  m->q4_previous=q4;
  for(unsigned j=0;j<sizeof(local_edges)/sizeof(local_edges[0]);j++)
   if(local_edges[j]>phase && local_edges[j]<next)next=local_edges[j];
  for(unsigned j=0;j<4;j++)
   if(adc_edges[j]>phase && adc_edges[j]<next)next=adc_edges[j];
  for(unsigned j=0;j<sizeof(edges_a)/sizeof(edges_a[0]);j++){
   double edge=phase+edges_a[j]-ap;
   if(edge>phase && edge<next)next=edge;
  }
  plant_step(m,(next-phase)/(OL_CLOCK_HZ*(double)BUCK_TICKS_PER_CPU_CYCLE),q1,q2,q3,q4);
  for(unsigned j=0;j<4;j++){
   if(next!=adc_edges[j])continue;
   m->adc_iin[j]=q1&&m->i>0?m->i:0;
   if(j==3U){
    double sampled=(m->adc_iin[0]+m->adc_iin[1]+m->adc_iin[2]+m->adc_iin[3])*.25;
    if(sampled>m->adc_peak)m->adc_peak=sampled;
   }
  }
  phase=next;
 }
}

static unsigned next_compare(unsigned n,unsigned requested,int skew,int b,int read_delay,unsigned limit)
{
 int a=(int)((n%BUCK_INPUTS_PER_REFRESH)*BUCK_PERIOD)+b+skew+read_delay;
 a=(a+(int)BUCK_REFRESH_PERIOD)%(int)BUCK_REFRESH_PERIOD;
 if(requested>limit && Buck_NextSlotIsRefresh((unsigned)a,(unsigned)b))
  return limit;
 return requested;
}

/* Offline candidate: transfer up to 40 permille from the refresh slot to
 * the first ordinary slot; second ordinary slot is unchanged. */
static unsigned next_compare_shape(unsigned n,unsigned requested,int skew,int b,int read_delay,unsigned limit,unsigned shift)
{
 if(!shift||limit!=BUCK_SHAPED_REFRESH_COMPARE)return next_compare(n,requested,skew,b,read_delay,limit);
 int a=((int)((n%BUCK_INPUTS_PER_REFRESH)*BUCK_PERIOD)+b+skew+read_delay+(int)BUCK_REFRESH_PERIOD)%(int)BUCK_REFRESH_PERIOD;
 return Buck_CompareForSlot(Buck_NextSlot((unsigned)a,(unsigned)b),requested,limit,shift);
}

enum { COLD, NO_LOAD, UNLOAD, REDUCED_TRANSFER, UNLOAD_LIGHT, LIGHT_LOAD, REDUCED_TRANSFER_REFERENCE, ADD_HEAVY, ABORT_PRECHARGE, ADD_HEAVY_REDUCED, TRANSFER_UP, TRANSFER_DOWN, TRANSFER_PULSE };
static int run(double vin,double r,double l,double cap,int skew,unsigned scenario)
{
 Plant m={0};
 BuckPattern p;
 BuckVoltage c={0};
#ifdef FINE_LOOP
 BuckVoltageFine fine={0};unsigned fine_cmp=0;
#endif
 unsigned cmp=0,sync_at=0,drop_at=0,light=BUCK_LIGHT_NORMAL,skip_entries=0,limit=BUCK_REFRESH_MAX_COMPARE,aborted=0;
 unsigned handoff_expected=0;
 unsigned shift=0,shift_max=0;
 BuckRedistribution redistrib={0};
 const BuckLightLimits limits={BUCK_HANDOFF_MV,BUCK_LIGHT_ENTER_MA,BUCK_LIGHT_EXIT_MA,
                              BUCK_LIGHT_EXIT_MV,BUCK_SKIP_HIGH_MV,BUCK_SKIP_LOW_MV};
 const BuckShapeLimits shape={BUCK_SHAPE_ARM_MA,BUCK_SHAPE_DROP_MA,BUCK_SHAPE_ARM_MV,BUCK_SHAPE_DROP_MV};
 const unsigned heavy_step=scenario==ADD_HEAVY||scenario==ADD_HEAVY_REDUCED;
 const unsigned disturbance=scenario>=TRANSFER_UP;
 const unsigned remove_at=8U*BUCK_PWM_HZ+1U,end=remove_at+(disturbance?2U*BUCK_PWM_HZ:heavy_step?8U*BUCK_PWM_HZ:3U*BUCK_PWM_HZ/5U);
 const double period_us=1e6*BUCK_PERIOD/BUCK_TIMER_HZ;
 double handoff=0,preload_v=0,stable_min=99,stable_max=0;
 double post_min=99,post_max=0,post_sum=0,last_outside=0,post100=0,post300=0; unsigned post_count=0;
 m.vin=vin;m.resistance=r;m.l=l;m.c=cap;m.min_sync=99;
 /* Sensitivity to lower effective transfer. The drop is a model input
  * chosen to exercise the additional headroom, not a measured MOS drop. */
 if(scenario==REDUCED_TRANSFER || scenario==REDUCED_TRANSFER_REFERENCE || scenario==ADD_HEAVY_REDUCED)m.high_side_drop=3.3;
 if(disturbance)m.high_side_drop=2.95;
 Buck_Reset(&p);
 for(unsigned n=0;n<end && !m.fault;n++){
  if(n==remove_at){
   preload_v=m.v;
   if(scenario==UNLOAD || scenario==UNLOAD_LIGHT)m.resistance=100000;
   if(heavy_step)m.resistance=10;
  }
  if(disturbance&&n>=remove_at){
   /* The observed output steps are represented by a reversible effective
    * power-transfer disturbance, NOT an identified hardware fault.
    * 0.75 V across 3 ms represents +/-~0.55V output at fixed duty. */
   double ts=(n-remove_at)*period_us/1e6;
   double x=ts<.003?ts/.003:1;
   if(scenario==TRANSFER_PULSE&&ts>=.25)x=ts<.253?1-(ts-.25)/.003:0;
   m.high_side_drop=2.95+(scenario==TRANSFER_DOWN?.75:-.75)*x;
  }
  if(scenario==ABORT_PRECHARGE&&m.armed&&!m.sync&&!aborted){
   m.resistance=20;aborted=1;
  }
  if(n>=1)Buck_Tick(&p);
  const unsigned mv=(unsigned)(m.v*1000),ma=(unsigned)(1000*m.v/m.resistance);
  if(n%BUCK_INPUTS_PER_REFRESH==0){
   if(!m.sync){
    unsigned previous=light;
    light=Buck_UpdateLight(&p,light,(uint16_t)mv,(uint16_t)ma,&limits);
    if((previous==BUCK_LIGHT_NORMAL)!=(light==BUCK_LIGHT_NORMAL))m.seeded=0;
    if(previous!=BUCK_LIGHT_SKIP && light==BUCK_LIGHT_SKIP)++skip_entries;
   }
   if(m.sync && (ma<BUCK_SYNC_DROP_MA || mv<BUCK_SYNC_DROP_VOUT_MV)){
    m.fault=17;m.sync=0;drop_at=n;
   }else if(m.sync && scenario!=REDUCED_TRANSFER_REFERENCE){
    unsigned old=limit;limit=Buck_UpdateRefreshLimit(limit,(uint16_t)mv,(uint16_t)ma,&shape);
    if(old!=limit){shift=0;redistrib.settled_ms=redistrib.permille=0;}
   }else if(!m.sync && light==BUCK_LIGHT_NORMAL && p.stage==BUCK_CLOSED && mv>=BUCK_SYNC_VOUT_MIN_MV &&
            mv<=BUCK_SYNC_VOUT_MAX_MV && ma>=BUCK_SYNC_IOUT_MA && (m.pending||mv>=BUCK_SYNC_REFRESH_REQUEST_MV)){
    if(m.pending){
     if(m.armed&&m.precharge_frames<BUCK_SYNC_BOOTSTRAP_FRAMES)++m.precharge_frames;
    }else if(m.qualify<BUCK_SYNC_SAMPLES&&++m.qualify==BUCK_SYNC_SAMPLES){
     if(p.duty>BUCK_REFRESH_DUTY_TRIM+BUCK_SYNC_DUTY_TRIM){
      p.duty-=BUCK_REFRESH_DUTY_TRIM;m.seeded=0;m.precharge_frames=0;m.pending=1;
      handoff_expected=Buck_InputCompare(p.duty);
     }else m.qualify=0;
    }
   }else if(!m.sync)m.qualify=m.pending=m.precharge_frames=0;
  }
  if(n%((BUCK_PWM_HZ+500U)/1000U)==0){
   /* Reuse the candidate firmware's exact ramp and comparison helpers. */
   shift=Buck_RedistributionStep(&redistrib,m.sync&&limit==BUCK_SHAPED_REFRESH_COMPARE&&mv>=BUCK_SHAPE_ARM_MV&&ma>=BUCK_SHAPE_DROP_MA,
                                 mv>=BUCK_REDIST_ARM_MV&&ma>=BUCK_SHAPE_ARM_MA);
   if(redistrib.permille>shift_max)shift_max=redistrib.permille;
  }
  unsigned requested=Buck_InputCompare(p.duty);
#ifdef FINE_LOOP
  if(m.sync&&m.seeded)requested=fine_cmp;
#endif
  const unsigned scheduled=(m.pending||m.armed)?next_compare_shape(n,requested,skew,1600,64,limit,shift):requested;
  const unsigned a=(unsigned)((n%BUCK_INPUTS_PER_REFRESH)*BUCK_PERIOD+1600+skew+64)%BUCK_REFRESH_PERIOD;
  /* Exercise a periodically busy ADC at the PWM boundary: the real IRQ
   * defers handoff until a whole qualified conversion has committed. */
  const unsigned adc_busy=(n/BUCK_INPUTS_PER_REFRESH)%7U==0U;
  if(!m.fault && !m.sync && !adc_busy && scheduled==cmp && Buck_RefreshArmWindow(a) &&
     (!m.pending||cmp==handoff_expected) &&
     ((m.pending&&(!m.armed||m.precharge_frames>=BUCK_SYNC_BOOTSTRAP_FRAMES))||(!m.pending&&m.armed))){
   if(!m.pending){
    m.precharge_frames=0;
    if(m.armed){m.armed=0;++m.disarm_count;m.seeded=0;}
   }else if(!m.armed){
    m.armed=1;m.precharge_frames=0;m.arm_pulses=m.refresh_pulses;++m.arm_count;
   }else if(m.precharge_frames>=BUCK_SYNC_BOOTSTRAP_FRAMES && a>=2U*BUCK_ALIGNMENT_MARGIN){
    m.sync_qualified_pulses=m.refresh_pulses-m.arm_pulses;
    if(m.sync_qualified_pulses<500){fprintf(stderr,"Q3 enabled before complete precharge\n");return 1;}
    m.sync=1;m.pending=0;m.seeded=0;sync_at=n;handoff=m.v;p.duty-=BUCK_SYNC_DUTY_TRIM;
   }
  }
  if(n%((BUCK_PWM_HZ+500U)/1000U)==0 && !m.fault && p.stage==BUCK_CLOSED && light==BUCK_LIGHT_NORMAL && !m.pending){
   /* In the disturbance experiments repeat the measured ADC quantization. */
   unsigned fb=disturbance?((mv+8U)/16U)*16U:mv;
#ifdef FINE_LOOP
   if(m.sync){
    if(!m.seeded){BuckFineTrack(&fine,p.duty,fb);m.seeded=1;}
    else BuckFineUpdate(&fine,fb);
    p.duty=BuckFinePermille(fine.duty_q16);fine_cmp=BuckFineCompare(fine.duty_q16);
   }else
#endif
   {if(!m.seeded){BuckVoltage_Track(&c,p.duty,fb);m.seeded=1;}
   else p.duty=BuckVoltage_Update(&c,fb);}
  }
  if(!m.fault)period(&m,n,cmp,skew);
  cmp=scheduled;
  if(n>remove_at-BUCK_PWM_HZ/2U && n<remove_at){
   if(m.v<stable_min)stable_min=m.v;
   if(m.v>stable_max)stable_max=m.v;
  }
  if(n>=remove_at && m.v>m.after_peak)m.after_peak=m.v;
  if(disturbance&&n>=remove_at){
   double ts=(n-remove_at)*period_us/1000.0,err=fabs(m.v-36.0);
   if(m.v<post_min)post_min=m.v;
   if(m.v>post_max)post_max=m.v;
   post_sum+=err;post_count++;
   if(err>.05)last_outside=ts;
   if(ts>=100&&ts<120&&err>post100)post100=err;
   if(ts>=300&&ts<320&&err>post300)post300=err;
  }
 }
 printf("case=%u Vin=%.1f R=%.0f L=%.0fuH C=%.0fuF skew=%d V=%.3f Vpk=%.3f "
        "Ipk=%.3f idealAdcPk=%.3f minSync=%.3f armV=%.3f ms=%.1f preStep=%.3f steadyV=%.3f..%.3f dropUs=%.0f duty=%u fault=%u light=%u skips=%u shape=%u meanRefreshI=%.3f\n",
        scenario,vin,r,l*1e6,cap*1e6,skew,m.v,m.peak_v,m.peak_i,m.adc_peak,sync_at?m.min_sync:0,handoff,
        sync_at*period_us/1000.0,preload_v,stable_min,stable_max,
        drop_at?(drop_at-remove_at)*period_us:0,p.duty,m.fault,light,skip_entries,
        limit==BUCK_SHAPED_REFRESH_COMPARE,m.refresh_samples?m.refresh_i_sum/m.refresh_samples:0.0);
 printf("  refresh pulses=%u armed=%u armCount=%u disarmCount=%u prechargePulses=%u shift=%u shiftMax=%u\n",m.refresh_pulses,m.armed,m.arm_count,m.disarm_count,m.sync_qualified_pulses,redistrib.permille,shift_max);
 if(disturbance){
  printf("DISTURBANCE case=%u Vmin=%.3f Vmax=%.3f meanAbs=%.4f err100ms=%.4f err300ms=%.4f lastOutside50mV=%.1fms fault=%u Imin=%.3f adcPk=%.3f finalV=%.3f\n",scenario,post_min,post_max,post_count?post_sum/post_count:99,post100,post300,last_outside,m.fault,m.min_sync,m.adc_peak,m.v);
  return m.fault||!m.sync||m.min_sync<-.05||m.adc_peak*1000>=BENCH_OCP_MA||m.peak_v*1000>=BENCH_OVP_MV||m.v<35.8||m.v>36.2;
 }
 if(m.adc_peak*1000>=BENCH_OCP_MA || m.peak_v*1000>=BENCH_OVP_MV)return 1;
 if(scenario==ABORT_PRECHARGE)return !aborted||m.fault||m.sync||m.armed||!m.disarm_count||m.v<35.8||m.v>36.2;
 if(heavy_step)return m.fault||!m.sync||m.sync_qualified_pulses<500||m.min_sync<-.05||m.v<35.8||m.v>36.2;
 if(scenario==NO_LOAD || scenario==UNLOAD_LIGHT || scenario==LIGHT_LOAD)
  return m.fault || sync_at!=0 || light==BUCK_LIGHT_NORMAL || skip_entries==0 ||
         m.peak_v>36.3 || m.v<35.8 || m.v>36.3 || m.adc_peak*1000>=BENCH_OCP_MA || m.refresh_pulses;
 if(scenario==UNLOAD)return !sync_at||m.fault!=17||m.min_sync<-.05;
 return m.fault||(36000.0/r>=BUCK_SYNC_IOUT_MA?!sync_at:sync_at!=0)||m.min_sync<-.05||
        (36000.0/r<BUCK_SYNC_IOUT_MA && m.refresh_pulses!=0)||
        (scenario==REDUCED_TRANSFER && m.sync && p.duty<=(limit==BUCK_SHAPED_REFRESH_COMPARE?BUCK_SHAPED_REFRESH_PERMILLE:BUCK_REFRESH_MAX_PERMILLE))||
        m.adc_peak*1000>=BENCH_OCP_MA||m.v<35.8||m.v>36.2;
}

int main(int argc,char **argv)
{
 int fail=0;
 (void)argv;
 if(argc>1){
  fail|=run(48.08,10,15e-6,901e-6,0,TRANSFER_UP);
  fail|=run(48.08,10,15e-6,901e-6,0,TRANSFER_DOWN);
  fail|=run(48.08,10,15e-6,901e-6,0,TRANSFER_PULSE);
  fail|=run(47.5,10,15e-6,450e-6,-(int)BUCK_ALIGNMENT_MARGIN,TRANSFER_UP);
  fail|=run(48.5,10,22e-6,901e-6,BUCK_ALIGNMENT_MARGIN,TRANSFER_DOWN);
  return fail;
 }
 /* Exercise the real one-slot shadow delay and a range of counter read
  * phases, including an A rollover within a B cycle. */
 for(int skew=-(int)BUCK_ALIGNMENT_MARGIN;skew<=(int)BUCK_ALIGNMENT_MARGIN;skew++){
  Plant m={.vin=48.5,.resistance=10,.l=15e-6,.c=450e-6,.i=3.6,.v=36,.sync=1,.armed=1};
  unsigned shadow=BUCK_MAX_COMPARE;
  for(unsigned n=0;n<2U*BUCK_INPUTS_PER_REFRESH;n++){
   const unsigned slot=n%BUCK_INPUTS_PER_REFRESH;
   const unsigned expected=slot==BUCK_INPUTS_PER_REFRESH-1U?BUCK_REFRESH_MAX_COMPARE:BUCK_MAX_COMPARE;
   if(shadow!=expected)return 1;
   period(&m,n,shadow,skew);
   for(int b=0;b<=(int)(BUCK_PERIOD-BENCH_PUBLISH_MARGIN);b+=128){
    unsigned ontime=next_compare(n,BUCK_MAX_COMPARE,skew,b,0,BUCK_REFRESH_MAX_COMPARE);
    unsigned delayed=next_compare(n,BUCK_MAX_COMPARE,skew,b,BUCK_PERIOD/2-BUCK_ALIGNMENT_MARGIN-1U,BUCK_REFRESH_MAX_COMPARE);
    const unsigned next_expected=slot==BUCK_INPUTS_PER_REFRESH-2U?BUCK_REFRESH_MAX_COMPARE:BUCK_MAX_COMPARE;
    if(ontime!=next_expected || delayed!=next_expected)return 1;
    int a_now=((int)(slot*BUCK_PERIOD)+b+skew+(int)BUCK_REFRESH_PERIOD)%(int)BUCK_REFRESH_PERIOD;
    if(Buck_RefreshArmWindow((unsigned)a_now) && ontime!=BUCK_MAX_COMPARE){fprintf(stderr,"Unsafe dedicated handoff window\n");return 1;}
    const unsigned delta=BUCK_PERIOD*40U/1000U;
    unsigned request=Buck_InputCompare(780U),shifted=next_compare_shape(n,request,skew,b,64,BUCK_SHAPED_REFRESH_COMPARE,delta);
    unsigned delayed_shift=next_compare_shape(n,request,skew,b,BUCK_PERIOD/2-BUCK_ALIGNMENT_MARGIN-1U,BUCK_SHAPED_REFRESH_COMPARE,delta);
    unsigned expect=slot==1U?BUCK_SHAPED_REFRESH_COMPARE-delta:slot==2U?request+delta:request;
    if(shifted!=expect || ((uint32_t)b+BUCK_PERIOD/2-BUCK_ALIGNMENT_MARGIN-1U<BUCK_PERIOD && delayed_shift!=expect)){fprintf(stderr,"Redistribution phase failed: skew=%d slot=%u b=%d, %u vs %u\n",skew,slot,b,shifted,expect);return 1;}
   }
   shadow=next_compare(n,BUCK_MAX_COMPARE,skew,1600,64,BUCK_REFRESH_MAX_COMPARE);
  }
  if(m.fault){fprintf(stderr,"PWM ceiling phase test failed at skew=%d\n",skew);return 1;}
 }
 puts("PWM ceiling phase sweep passed");
 DisplayFilter ntc={0};
 fail|=FilterDisplay(&ntc,2200)!=2200;
 fail|=FilterDisplay(&ntc,4095)!=2200;
 fail|=FilterDisplay(&ntc,2200)!=2200;
 fail|=FilterDisplay(&ntc,0)!=2200;
 fail|=FilterDisplay(&ntc,2200)!=2200;
 uint16_t filtered=0;
 for(unsigned n=0;n<40;n++)filtered=FilterDisplay(&ntc,2450);
 fail|=filtered<2448||filtered>2450;
 if(fail){fprintf(stderr,"NTC display impulse or sustained step test failed\n");return 1;}
 puts("NTC display single-sample spikes rejected and persistent change followed");
 fail|=run(48,20,15e-6,901e-6,0,COLD);
 fail|=run(48,10,15e-6,901e-6,0,COLD);
 fail|=run(48.5,10,15e-6,450e-6,BUCK_ALIGNMENT_MARGIN,COLD);
 fail|=run(47.5,10,22e-6,901e-6,-(int)BUCK_ALIGNMENT_MARGIN,COLD);
 fail|=run(48,100000,15e-6,901e-6,0,NO_LOAD);
 fail|=run(48.5,100000,15e-6,450e-6,BUCK_ALIGNMENT_MARGIN,NO_LOAD);
 fail|=run(47.5,100000,22e-6,901e-6,-(int)BUCK_ALIGNMENT_MARGIN,NO_LOAD);
 fail|=run(48,360,15e-6,901e-6,0,LIGHT_LOAD);
 fail|=run(48,20,15e-6,450e-6,0,UNLOAD_LIGHT);
 fail|=run(48,10,15e-6,450e-6,0,UNLOAD);
 fail|=run(48.14,20,15e-6,901e-6,0,REDUCED_TRANSFER);
 fail|=run(48.14,10,15e-6,901e-6,0,REDUCED_TRANSFER_REFERENCE);
 fail|=run(48.14,10,15e-6,901e-6,0,REDUCED_TRANSFER);
 fail|=run(47.5,10,15e-6,450e-6,-(int)BUCK_ALIGNMENT_MARGIN,REDUCED_TRANSFER);
 fail|=run(48.0,10.5,15e-6,901e-6,0,COLD);
 fail|=run(48.0,20,15e-6,901e-6,0,ADD_HEAVY);
 fail|=run(48.0,10,15e-6,901e-6,0,ABORT_PRECHARGE);
 fail|=run(48.5,20,22e-6,450e-6,BUCK_ALIGNMENT_MARGIN,COLD);
 fail|=run(47.5,20,15e-6,450e-6,-BUCK_ALIGNMENT_MARGIN,COLD);
 fail|=run(48.14,20,15e-6,901e-6,0,ADD_HEAVY_REDUCED);
 return fail;
}

