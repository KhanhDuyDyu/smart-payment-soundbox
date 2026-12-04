/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
/* USER CODE END Includes */
/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
/* USER CODE END PTD */
/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* USER CODE END PD */
/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */
/* USER CODE END PM */
/* Private variables ---------------------------------------------------------*/
UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;
UART_HandleTypeDef huart6;
/* USER CODE BEGIN PV */
/* USER CODE END PV */
/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART6_UART_Init(void);
/* USER CODE BEGIN PFP */
/* USER CODE END PFP */
/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
// SmartPaymentBox - NUCLEO-F401RE, original BoxESP and /mp3/0001..0023.
// USART1 ESP 115200, USART2 logs 115200, USART6 DFPlayer 9600.
#define VOLUME 18
#define CAPACITY 12
static uint32_t queue[CAPACITY];
static unsigned head, count;
static uint8_t tracks[48];
static unsigned n, pos;
static const uint16_t duration_ms[24] = {
  0,392,340,418,471,418,340,340,340,392,392,366,445,
  445,471,340,340,340,340,471,601,680,314,1045
};

// Buffer incoming ESP bytes even during DFPlayer transmissions.
static uint8_t fifo[256], rd, wr;
static int overflow;
static void collect(void)
{
  uint8_t c;
  while (HAL_UART_Receive(&huart1,&c,1,0)==HAL_OK) {
    if ((uint8_t)(wr+1)==rd) overflow=1;
    else fifo[wr++]=c;
  }
  if (__HAL_UART_GET_FLAG(&huart1,UART_FLAG_ORE)) {
    __HAL_UART_CLEAR_OREFLAG(&huart1);
    overflow=1;
  }
}
static int send_bytes(UART_HandleTypeDef *port,const uint8_t *data,unsigned len)
{
  for(unsigned i=0;i<len;i++) {
    uint32_t t=HAL_GetTick();
    while(!__HAL_UART_GET_FLAG(port,UART_FLAG_TXE)) {
      collect();
      if(HAL_GetTick()-t>20) return 0;
    }
    port->Instance->DR=data[i];
    collect();
  }
  return 1;
}
static void report(const char *msg)
{
  const uint8_t lf=10;
  send_bytes(&huart2,(const uint8_t*)msg,strlen(msg));
  send_bytes(&huart2,&lf,1);
  send_bytes(&huart1,(const uint8_t*)msg,strlen(msg));
  send_bytes(&huart1,&lf,1);
}
static unsigned last_cmd,last_value;
static int command(uint8_t cmd,uint16_t value)
{
  uint8_t b[]={0x7E,0xFF,6,cmd,0,value>>8,value&255,0,0,0xEF};
  uint16_t sum=0;
  for(unsigned i=1;i<=6;i++) sum-=b[i];
  b[7]=sum>>8;
  b[8]=(uint8_t)sum;
  last_cmd=cmd;last_value=value;
  HAL_StatusTypeDef rc=HAL_UART_Transmit(&huart6,b,sizeof b,100);
  if(rc!=HAL_OK){
    char m[80];
    snprintf(m,sizeof m,"STM TX FAIL status=%u cmd=0x%02X arg=%u",(unsigned)rc,last_cmd,last_value);
    report(m);
  }
  return rc==HAL_OK;
}
static void add(unsigned id){tracks[n++]=(uint8_t)id;}
static void words(uint32_t amount)
{
  n=0;
  if(!amount){add(23);return;} // B1 test
  add(21); // Mo phong
  add(20); // Da nhan
  uint32_t d=1000000000u;
  for(int i=3;i>=0;i--,d/=1000){
    unsigned g=amount/d%1000;
    if(!g)continue;
    unsigned h=g/100,t=g/10%10,u=g%10;
    int hundreds=h||amount/d>=1000;
    if(hundreds){add(h+1);add(11);}
    if(t>1){add(t+1);add(12);}
    else if(t)add(13);
    else if(u&&hundreds)add(14);
    if(u)add(u==1&&t>1?15:u==5&&t?16:u+1);
    if(i)add(16+i);
  }
  add(22);
}
static void enqueue(uint32_t amount)
{
  if(count==CAPACITY){report("FULL");return;}
  queue[(head+count)%CAPACITY]=amount;
  count++;
  report("QUEUED");
}
static void receive_amount(void)
{
  static uint32_t value;
  static int bad;
  collect();
  if(overflow){overflow=0;rd=wr;bad=1;report("UART OVERFLOW - RETRY");}
  while(rd!=wr){
    unsigned c=fifo[rd++];
    if(c=='\n'){
      if(!bad&&value)enqueue(value);
      else report("INVALID");
      value=0;bad=0;
    }else if(c!='\r'){
      if(c<'0'||c>'9'||value>(UINT32_MAX-(c-'0'))/10)bad=1;
      else value=value*10+c-'0';
    }
  }
}
static int busy(void){return HAL_GPIO_ReadPin(GPIOB,GPIO_PIN_0)==GPIO_PIN_RESET;}
static int df_error,ended,volume_seen,count_seen;
static void read_player(void)
{
  static uint8_t f[10],used;
  uint8_t c;
  if(__HAL_UART_GET_FLAG(&huart6,UART_FLAG_ORE)){
    __HAL_UART_CLEAR_OREFLAG(&huart6);used=0;
  }
  while(HAL_UART_Receive(&huart6,&c,1,0)==HAL_OK){
    if(!used&&c!=0x7E)continue;
    f[used++]=c;
    if(used<10)continue;
    used=0;
    uint16_t sum=0;
    for(unsigned i=1;i<=6;i++)sum-=f[i];
    if(f[1]!=255||f[2]!=6||f[9]!=239||f[7]!=(sum>>8)||f[8]!=(sum&255))continue;
    unsigned v=((unsigned)f[5]<<8)|f[6];
    char m[96];
    switch(f[3]){
    case 0x40:
      df_error=1;
      snprintf(m,sizeof m,"DF ERROR 0x%04X | last cmd=0x%02X arg=%u",v,last_cmd,last_value);
      report(m);break;
    case 0x43:
      volume_seen=1;snprintf(m,sizeof m,"VOLUME = %u",v);report(m);break;
    case 0x48:
      count_seen=1;snprintf(m,sizeof m,"SD FILE COUNT = %u",v);report(m);break;
    case 0x3D: ended=1;break;
    case 0x3B: report("SD REMOVED");break;
    default: break;
    }
  }
}
static void playback(void)
{
  static int active,waiting,sawHigh,sawStart,timed;
  static uint32_t start;
  read_player();
  if(!active){
    if(!count)return;
    words(queue[head]);head=(head+1)%CAPACITY;count--;
    pos=0;active=1;waiting=0;timed=0;df_error=0;
    HAL_GPIO_WritePin(GPIOA,GPIO_PIN_5,GPIO_PIN_SET);
  }
  if(!waiting){
    // Always issue PLAY, even if BUSY is stuck low.
    char m[48];
    snprintf(m,sizeof m,"PLAY /mp3/%04u.mp3",(unsigned)tracks[pos]);
    report(m);
    sawHigh=!busy();sawStart=0;ended=0;
    if(!command(0x12,tracks[pos]))df_error=1;
    start=HAL_GetTick();waiting=1;
    return;
  }
  int low=busy();
  if(!low)sawHigh=1;
  if(sawHigh&&low)sawStart=1;
  uint32_t dt=HAL_GetTick()-start;
  unsigned length=duration_ms[tracks[pos]];
  if((ended||(sawStart&&!low))&&dt>=length+150u){
    // A finish frame or a complete BUSY cycle confirms playback.
  }else if(dt>=length+550u){
    timed=1; // Only an estimate for the supplied MP3 set.
  }else return;
  waiting=0;
  if(++pos==n){
    active=0;
    HAL_GPIO_WritePin(GPIOA,GPIO_PIN_5,GPIO_PIN_RESET);
    report(df_error?"ERROR - SEE PREVIOUS CODE":
           timed?"SENT - BUSY UNCONFIRMED":"DONE - PLAYER SIGNAL");
  }
}
static void listen_ms(uint32_t delay)
{
  uint32_t t=HAL_GetTick();
  while(HAL_GetTick()-t<delay){read_player();collect();}
}
static void Soundbox_Init(void)
{
  report("SMARTBOX V2 - BOOT");
  HAL_Delay(3000);
  __HAL_UART_CLEAR_OREFLAG(&huart6);
  command(9,2);listen_ms(900);
  command(6,VOLUME);listen_ms(300);
  command(0x43,0);listen_ms(450);
  if(!volume_seen)report("NO VOLUME REPLY");
  command(0x48,0);listen_ms(550);
  if(!count_seen)report("NO SD COUNT REPLY");
  report("READY V2 - AUTO BEEP / B1 / WEB");
  enqueue(0);
}
static void Soundbox_Run(void)
{
  static int down;
  static uint32_t last;
  receive_amount();
  int key=HAL_GPIO_ReadPin(GPIOC,GPIO_PIN_13)==GPIO_PIN_RESET;
  if(key&&!down&&HAL_GetTick()-last>300){last=HAL_GetTick();enqueue(0);}
  down=key;
  playback();
}
/* USER CODE END 0 */
/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{
  /* USER CODE BEGIN 1 */
  /* USER CODE END 1 */
  /* MCU Configuration--------------------------------------------------------*/
  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();
  /* USER CODE BEGIN Init */
  /* USER CODE END Init */
  /* Configure the system clock */
  SystemClock_Config();
  /* USER CODE BEGIN SysInit */
  /* USER CODE END SysInit */
  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART2_UART_Init();
  MX_USART1_UART_Init();
  MX_USART6_UART_Init();
  /* USER CODE BEGIN 2 */
  Soundbox_Init();
  /* USER CODE END 2 */
  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
    Soundbox_Run();
  }
  /* USER CODE END 3 */
}
/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE2);
  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }
  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}
/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{
  /* USER CODE BEGIN USART1_Init 0 */
  /* USER CODE END USART1_Init 0 */
  /* USER CODE BEGIN USART1_Init 1 */
  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */
  /* USER CODE END USART1_Init 2 */
}
/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{
  /* USER CODE BEGIN USART2_Init 0 */
  /* USER CODE END USART2_Init 0 */
  /* USER CODE BEGIN USART2_Init 1 */
  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */
  /* USER CODE END USART2_Init 2 */
}
/**
  * @brief USART6 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART6_UART_Init(void)
{
  /* USER CODE BEGIN USART6_Init 0 */
  /* USER CODE END USART6_Init 0 */
  /* USER CODE BEGIN USART6_Init 1 */
  /* USER CODE END USART6_Init 1 */
  huart6.Instance = USART6;
  huart6.Init.BaudRate = 9600;
  huart6.Init.WordLength = UART_WORDLENGTH_8B;
  huart6.Init.StopBits = UART_STOPBITS_1;
  huart6.Init.Parity = UART_PARITY_NONE;
  huart6.Init.Mode = UART_MODE_TX_RX;
  huart6.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart6.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart6) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART6_Init 2 */
  /* USER CODE END USART6_Init 2 */
}
/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */
  /* USER CODE END MX_GPIO_Init_1 */
  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
  /*Configure GPIO pin : PC13 */
  GPIO_InitStruct.Pin = GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);
  /*Configure GPIO pin : LD2_Pin */
  GPIO_InitStruct.Pin = LD2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(LD2_GPIO_Port, &GPIO_InitStruct);
  /*Configure GPIO pin : PB0 */
  GPIO_InitStruct.Pin = GPIO_PIN_0;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
  /* USER CODE BEGIN MX_GPIO_Init_2 */
  /* USER CODE END MX_GPIO_Init_2 */
}
/* USER CODE BEGIN 4 */
/* USER CODE END 4 */
/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
