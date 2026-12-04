#pragma once
// Include once in main.c (USER CODE BEGIN Includes).
#include "main.h"
extern UART_HandleTypeDef huart1, huart2, huart6;
static uint32_t now(void){return HAL_GetTick();}
static void report(const char *s){
 while(*s){
  uint8_t c=(uint8_t)*s++;
  HAL_UART_Transmit(&huart2,&c,1,20);
  HAL_UART_Transmit(&huart1,&c,1,20);
 }
 uint8_t lf=10;
 HAL_UART_Transmit(&huart2,&lf,1,20);
 HAL_UART_Transmit(&huart1,&lf,1,20);
}
static void command(uint8_t c,unsigned v){
 uint8_t b[]={126,255,6,c,0,v>>8,v&255,0,0,239};
 uint16_t sum=0;
 for(int i=1;i<=6;i++)sum-=b[i];
 b[7]=sum>>8;b[8]=sum;
 HAL_UART_Transmit(&huart6,b,10,100);
}
static unsigned tracks[48],n,pos;
static void add(unsigned t){tracks[n++]=t;}
static void words(uint32_t x){
 n=0;if(!x){add(23);return;}
 add(21);add(20);
 uint32_t d=1000000000;
 for(int i=3;i>=0;i--,d/=1000){
  unsigned g=x/d%1000,h=g/100,t=g/10%10,u=g%10;
  if(!g)continue;
  int hundreds=h||x/d>=1000;
  if(hundreds){add(h+1);add(11);}
  if(t>1){add(t+1);add(12);}
  else if(t)add(13);
  else if(u&&hundreds)add(14);
  if(u)add(u==1&&t>1?15:u==5&&t?16:u+1);
  if(i)add(16+i);
 }
 add(22);
}
static uint32_t queue[12];
static unsigned head,count;
static void push(uint32_t x){
 if(count==12){report("FULL");return;}
 queue[(head+count++)%12]=x;report("QUEUED");
}
static void receive(void){
 static uint32_t value;
 static int bad;
 uint8_t c;
 while(HAL_UART_Receive(&huart1,&c,1,0)==HAL_OK){
  if(c==10){
   if(!bad&&value)push(value);else report("INVALID");
   value=0;bad=0;
  }else if(c!=13){
   if(c<48||c>57||value>(UINT32_MAX-(c-48))/10)bad=1;
   else value=value*10+c-48;
  }
 }
}
static void playback(void){
 static unsigned state;
 static uint32_t start;
 if(!state){
  if(!count)return;
  words(queue[head]);head=(head+1)%12;count--;
  pos=0;state=1;start=now();HAL_GPIO_WritePin(GPIOA,GPIO_PIN_5,GPIO_PIN_SET);
 }
 unsigned busy=HAL_GPIO_ReadPin(GPIOB,GPIO_PIN_0)==GPIO_PIN_RESET;
 uint32_t elapsed=now()-start;
 if(state==1&&!busy&&elapsed>=120){
  command(0x12,tracks[pos]);state=2;start=now();
 }else if(state==2&&busy){state=3;start=now();}
 else if(state==3&&!busy){
  start=now();state=1;
  if(++pos==n){state=0;HAL_GPIO_WritePin(GPIOA,GPIO_PIN_5,GPIO_PIN_RESET);report("DONE");}
 }else if(elapsed>(state==2?3000u:15000u)){
  state=0;HAL_GPIO_WritePin(GPIOA,GPIO_PIN_5,GPIO_PIN_RESET);report("CHECK BUSY / SD / MP3");
 }
}
static void Soundbox_Init(void){
 HAL_Delay(2200);
 command(9,2);
 HAL_Delay(700);
 command(6,5);
 HAL_Delay(250);
 report("READY");
}
static void Soundbox_Run(void){
 static unsigned down;
 static uint32_t last;
 receive();
 unsigned key=HAL_GPIO_ReadPin(GPIOC,GPIO_PIN_13)==GPIO_PIN_RESET;
 if(key&&!down&&now()-last>300){last=now();push(0);}
 down=key;
 playback();
}
