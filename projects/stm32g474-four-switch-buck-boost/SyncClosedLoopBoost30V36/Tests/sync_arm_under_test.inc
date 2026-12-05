uint32_t Board_TryArmSync(uint32_t compare)
{
  uint32_t cnt=HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].CNTxR;
  uint32_t input_phase=HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_B].CNTxR;
  if(!__get_PRIMASK() ||
     HRTIM1->sTimerxRegs[HRTIM_TIMERINDEX_TIMER_A].CMP1xR!=compare ||
     (HRTIM1->sCommonRegs.OENR & OL_ALL_OUTPUTS)!=(OL_PWM_OUTPUTS|HRTIM_OUTPUT_TA1) ||
     (GPIOA->IDR & GPIO_PIN_9))Board_FatalOff();
  /* A shortened first Q3 pulse must stay inside the hardware dead-time window. */
  if(cnt<BOOST_DEAD_PWM_COUNTS || cnt+BOOST_SYNC_ARM_MARGIN_COUNTS>=compare)return 0U;
  /* Start in the second output period, after Q1 has conducted through one
   * complete 200 kHz cycle following the input bootstrap refresh. */
  if(input_phase<BOOST_SYNC_INPUT_ARM_MIN_PHASE || input_phase>=BOOST_SYNC_INPUT_ARM_MAX_PHASE)return 0U;
  GPIOA->AFR[1]=(GPIOA->AFR[1]&~0xF0U)|0xD0U;
  GPIOA->OSPEEDR|=0x000C0000U;
  GPIOA->MODER=(GPIOA->MODER&~0x000C0000U)|0x00080000U;
  HRTIM1->sCommonRegs.OENR=HRTIM_OUTPUT_TA2;
  return 1U;
}

