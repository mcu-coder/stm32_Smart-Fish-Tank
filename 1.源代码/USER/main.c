#include "stm32f10x.h"

#include "sys.h"
#include "led.h"
#include "bmp.h"
#include "oled.h"
#include "adc.h"
#include "ds18b20.h"
#include "timer.h"
#include "delay.h"
#include "usart.h"
#include "usart2.h"
#include "cJSON.h"
#include "sr04.h"

int LED_STATUS = 0;
int FAN_STATUS = 0;

char WIFIName[] = "ESP8266-WIFI";
char WIFIpwd[] = "12345678";

int temp_up = 35,temp_down = 15;     // 温度上下限
int tds_up = 90,tds_down = 0;      // 水质上下限
int level_up = 5,level_down = 60;  // 水位上下限

int maxHighLevel = 5;                // 换水最高水位

int feedTime = 30;               // 喂食时间
int cacheFeedTime = 30;          // 缓存喂食时间     
int sendDataTime = 3;            // 数据发送时间
int cacheSendTime = 3;           // 缓存数据发送时间


#define LED   PAout(2)     // LED
#define BUZZ  PAout(4)     // 蜂鸣器

#define JD1		PAout(8)     	// 继电器1-抽水
#define JD2   PAout(5)			// 继电器2-放水
#define JD3   PAout(6)			// 继电器3-加热
#define JD4   PAout(7)     	// 继电器4-降温

#define KEY_EDIT PBin(13)   // 设置按钮
#define KEY_NEXT PBin(14)  // 切换按钮
#define KEY_SWIT PBin(15)  // 下一页按钮
#define KEY_ADD  PAin(11)  // 加一按钮
#define KEY_DEC  PBin(12)  // 减一按钮

#define TEST PCout(13)

#define SG90_CLOSE  175    // 舵机关闭
#define SG90_OPEN   185    // 舵机打开

// 上位机数据处理
int connectFlag = 0;       // 连接成功标志位
int handleFlag = 0;        // 判断上位机发送的数据需要处理哪一个
int sendFlag = 0;          // 定时器时间到了该位置一表示发送数据
int initFlag = 0;          // ESP8266初始化成功标志位
int paramFlag = 1;         // 是否开启参数检查
int changeWaterFlag = 0;   // 换水标志位

int feedFlag = 0;          // 是否喂食
int feedEndFlag = 0;       // 喂食结束


unsigned char temp = 0,level = 0; // 温度,湿度

void paramCheck( void );             // 检查参数是否超过
void handleData( void );             // 上位机数据处理
void co2Process(void);               // CO2数据处理
void DisplayUI( void );              // 固定页面UI渲染
void paramEdit( void );              // 阈值参数设置
void editUiDisplay( int pageIndex ); // 设置页面UI初始化
void runAlter(int cursor,int count); // 执行参数修改
        
extern char *USARTx_RX_BUF;         // 串口数据缓存
extern float TDS_value;	

int main(void)
{
	int time;
	delay_init();
	LED_Init();
  OLED_Init();
	Adc_Init();
	DS18B20_Init();	                  // 温度初始化
	HC_SR04Config();                  // 超声波初始化
  
	ESP8266Init(WIFIName,WIFIpwd);
	OLED_Clear();
	while(1){
		DisplayUI();
		if( time++ > 5 ){
			time = 0;
			temp  =  getTemperture();           // 获取温度
			delay_ms(1000);
			delay_ms(1000);
			temp  =  getTemperture();           // 获取温度
			TDS_Value_Conversion();             // 获取TDS水质值
		}
		level =  Getlength();         // 获取水位
		OLED_ShowNum(45,0,temp,2,16,1);
		OLED_ShowNum(45,16,level,3,16,1);
		OLED_ShowNum(45,32,TDS_value,3,16,1);
		OLED_ShowNum(76,48,cacheFeedTime,3,16,1);
		OLED_Refresh();
		
		// 开始喂食
	  if( feedFlag ){
			TIM_SetCompare4(TIM2,SG90_OPEN);
			// 等待喂食结束
			if( feedEndFlag ){
				feedFlag = 0;
				feedEndFlag = 0;
			  feedTime = cacheFeedTime;
				TIM_SetCompare4(TIM2,SG90_CLOSE);
			}
		}
		
    // 进入设置页面
		if( !KEY_EDIT ){      
			while( !KEY_EDIT ); // 防抖
			paramEdit();        // 进入参数设置
			// 刷新参数提示按钮（每次进入设置以后出来这个按钮没有，需要更新一下）
			if( !paramFlag ) OLED_ShowChLength(105,2,62,1);
			else OLED_ShowString(105,2,"  ",16,1);
		}
		
		// 切换参数提醒设置
		if( !KEY_NEXT ){      
			while( !KEY_NEXT );
			paramFlag = !paramFlag;  
			if( !paramFlag ){   // 关闭提示
				JD2 = 0;JD3 = 0;JD4 = 0;JD1 = 0;BUZZ = 0;
				OLED_ShowChLength(105,2,62,1);
			}else{
				OLED_ShowString(105,2,"  ",16,1);
			}
      OLED_Refresh();			
		}
		
		// 上位机更改数据
		if( handleFlag ) handleData();
		
		// 3s上传一次数据
		if( sendFlag && 1){      
			ESP8266Pub(temp,level,TDS_value);
			sendFlag = 0;                 // 重置标志位
			sendDataTime = cacheSendTime; // 刷新发送时间
		}
		// 检查参数是否超出范围（开启了参数检查）
		if( paramFlag ) paramCheck();   
		
		delay_ms(100);
	}
}


// 绘制固定不变的UI画面
void DisplayUI( void ){
	
	// 显示汉字
	OLED_ShowChLength(0,0,11,2);
	OLED_ShowChLength(0,16,87,2);
	OLED_ShowChLength(0,32,67,2);
	OLED_ShowChLength(0,48,75,4);

	
	// 汉字冒号
	OLED_ShowString(33,0,":",16,1);
	OLED_ShowString(33,16,":",16,1);
	OLED_ShowString(33,32,":",16,1);
	OLED_ShowString(65,48,":",16,1);
 
	
}

// 处理阈值参数
void handleData( void ){
	cJSON *data = NULL;
	cJSON *upData = NULL;
	cJSON *downData = NULL;
	
	data = cJSON_Parse( (const char *)USARTx_RX_BUF );
	
	switch( handleFlag ){
		case 1:
			LED = 1;
			break;
		case 2:
			LED = 0;
			break;
		case 3:
			break;
		 
	}
	// USART_SendString(USART2,(char *)USARTx_RX_BUF);
	clearCache();
	cJSON_Delete(data);
	handleFlag = 0;
	USART_RX_STA = 0;
}

void paramEdit( void ){
	int pageIndex = 0,cursor = 0,alterTip = 0,beforeCursor = 0;
	// 初始化UI
	OLED_Clear();
	OLED_ShowString(112,0,"<",16,1);
	
	while( 1 ){
		editUiDisplay(pageIndex); // UI显示
		if( !KEY_NEXT ){
			while( !KEY_NEXT );
			beforeCursor = (cursor % 4) * 16;            // 拿到之前的修改显示位置
			cursor++;		                                  
			cursor = (cursor % 4) + 4 * pageIndex;   		 // 得到第几个数据
			alterTip = (cursor % 4) * 16;            		 // 提示按钮的显示行
			OLED_ShowString(112,beforeCursor," ",16,1);  // 显示提示<
			OLED_ShowString(112,alterTip,"<",16,1);      // 显示提示< 
		}
	 
		if( handleFlag ) handleData();
		OLED_Refresh(); 
	}
}

// 执行修改param1执行类型 游标
void runAlter(int cursor,int count){
	int countResult;
	
	switch( cursor ){
		case 0:
			countResult = temp_up + count;
		  temp_up = countResult>0?countResult:0;
			break;
		case 1:
			countResult = temp_down + count;
		  temp_down = countResult>0 ? countResult : 0;
			break;
		case 2:
			countResult = level_up + count;
		  level_up = countResult>0 ? countResult : 0;
			break;
		case 3:
			countResult = level_down + (count * 5);
		  level_down = countResult>0 ? countResult : 0;
			break;
		 
	}
}


// 设置初始化UI
void editUiDisplay( int pageIndex ){
	// 如果是第一页显示第一页
	if( pageIndex == 0){
		// 显示汉字
		OLED_ShowChLength(0,0,23,4);
		OLED_ShowChLength(0,16,27,4);
		OLED_ShowChLength(0,32,83,4);
		OLED_ShowChLength(0,48,87,4);
		
	 
		
		// 显示测量值
		OLED_ShowNum(76,0,temp_up,2,16,1);
		OLED_ShowNum(76,16,temp_down,2,16,1);
		OLED_ShowNum(76,32,level_up,2,16,1);
		OLED_ShowNum(76,48,level_down,2,16,1);
		return;
	}
	if( pageIndex == 1 ){
		// 显示第二页
	OLED_ShowChLength(0,0,67,4);
	OLED_ShowChLength(0,16,71,4);

	OLED_ShowChLength(0,32,75,4);
	OLED_ShowChLength(0,48,79,4);
	
	// 显示冒号
	OLED_ShowString(65,0,":",16,1);
	OLED_ShowString(65,16,":",16,1);
	OLED_ShowString(65,32,":",16,1);
	OLED_ShowString(65,48,":",16,1);
	 
	}
	OLED_Refresh();
	
}

// 检查个参数是否超出范围
void paramCheck( void ){
	int buzzFlag; // 保存蜂鸣器的状态
	
	buzzFlag = 0;

	if( !changeWaterFlag ){
		// 1.检查水位是否超过范围
		if( level && level <= level_up ){
			JD2 = 1;  // 继电器1工作(放水)
			JD1 = 0;  // 继电器1停止(停止抽水)
			// buzzFlag = 1;
		}else if( level && level >= level_down ){
			JD2 = 0;  // 继电器1停止(停止放水)
			JD1 = 1;  // 继电器1工作(抽水)
			// buzzFlag = 1;
		}else{
			JD2 = 0;  // 继电器1停止(停止放水)
			JD1 = 0;  // 继电器1停止(停止抽水)
		}
	}
	
	  
	// 控制蜂鸣器
	if( buzzFlag ){
		BUZZ = 1;
	}else{
		BUZZ = 0;
	}
}




