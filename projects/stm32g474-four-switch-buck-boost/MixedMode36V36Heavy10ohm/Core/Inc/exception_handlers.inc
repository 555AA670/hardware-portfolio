void ADC1_2_IRQHandler(void){HAL_ADC_IRQHandler(&ol_adc1);}
void SysTick_Handler(void){HAL_IncTick();}
void USART1_IRQHandler(void){HAL_UART_IRQHandler(&ol_uart);}
__asm void HardFault_Handler(void){
 IMPORT Board_FatalOff
 B Board_FatalOff
}
__asm void NMI_Handler(void){
 IMPORT Board_FatalOff
 B Board_FatalOff
}
__asm void MemManage_Handler(void){
 IMPORT Board_FatalOff
 B Board_FatalOff
}
__asm void BusFault_Handler(void){
 IMPORT Board_FatalOff
 B Board_FatalOff
}
__asm void UsageFault_Handler(void){
 IMPORT Board_FatalOff
 B Board_FatalOff
}
void SVC_Handler(void){}
void DebugMon_Handler(void){}
void PendSV_Handler(void){}

