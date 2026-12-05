/* Main is sole TX producer, ISR sole consumer. Copy with IRQs ENABLED;
 * publish only after the complete line is in the ring. */
#define TX_BYTES 4096U
static uint8_t tx[TX_BYTES],rx;
static volatile uint32_t tx_head,tx_tail,tx_busy,tx_length;
static char rx_line[24];static uint32_t rx_length,rx_invalid;
static void TxKick(void)
{
 if(!tx_busy&&tx_head!=tx_tail){
  uint32_t n=tx_head>=tx_tail?tx_head-tx_tail:TX_BYTES-tx_tail;
  if(n>128U)n=128U;tx_length=n;tx_busy=1U;
  if(HAL_UART_Transmit_IT(&ol_uart,&tx[tx_tail],(uint16_t)n)!=HAL_OK){tx_busy=0U;StopLocked(F_MAIN);}
 }
}
static int Log(const char *fmt,...)
{
 char line[480];va_list args;uint32_t free_bytes,p,head;int n;
 va_start(args,fmt);n=vsnprintf(line,sizeof(line),fmt,args);va_end(args);
 if(n<=0||n>=(int)sizeof(line))return 0;
 head=tx_head;free_bytes=(tx_tail+TX_BYTES-head-1U)%TX_BYTES;
 if(free_bytes<(uint32_t)n)return 0;
 for(int k=0;k<n;++k){tx[head]=(uint8_t)line[k];head=(head+1U)%TX_BYTES;}
 __DMB();p=Lock();tx_head=head;TxKick();Unlock(p);return 1;
}
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *uart)
{
 if(uart!=&ol_uart)return;
 tx_tail=(tx_tail+tx_length)%TX_BYTES;tx_busy=0U;
 {uint32_t p=Lock();TxKick();Unlock(p);}
}
void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart){if(uart==&ol_uart)Board_FatalOff();}
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
 if(uart!=&ol_uart)return;
 if(rx=='\r'||rx=='\n'){
  uint32_t p;rx_line[rx_length]=0;if(rx_invalid)rx_line[0]=0;p=Lock();
  if(!strcmp(rx_line,"ESTOP")){StopLocked(F_STOP);estop_ack=1U;}
  else if(!strcmp(rx_line,"STOP")){StopLocked(0U);stop_ack=1U;}
  else if(!strcmp(rx_line,"START")){
   if(cb_ready&&!cb_start_used&&!cb_running&&!cb_fault&&!start_pending){cb_start_used=1U;start_pending=1U;}
   else reject_ack=1U;
  }else if(!strcmp(rx_line,"TRACE")&&!cb_running){trace_dump=1U;trace_read=0U;}
  Unlock(p);rx_length=rx_invalid=0U;
 }else if(rx_length<sizeof(rx_line)-1U)rx_line[rx_length++]=(char)rx;
 else rx_invalid=1U;
 if(HAL_UART_Receive_IT(&ol_uart,&rx,1U)!=HAL_OK)Board_FatalOff();
}
