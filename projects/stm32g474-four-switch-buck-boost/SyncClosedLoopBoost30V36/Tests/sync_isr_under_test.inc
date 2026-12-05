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
