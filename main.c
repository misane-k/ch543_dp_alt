/********************************** (C) COPYRIGHT *******************************
* File Name          : main.C
* Author             : WCH
* Version            : V1.0
* Date               : 2022/04/28
* Description        : CH543 PD Sink功能, 固定请求5V3A档位
*                      Notice that this example also needs to add TIMER.C file.
*********************************************************************************
* Copyright (c) 2021 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
********************************************************************************/


/*******************************************************************************/
/* 相关宏定义 */
#define PD_PROT_EXAM 1

/*******************************************************************************/
/* 头文件包含 */
#include <stdio.h>
#include "CH543.H"
#include "DEBUG.H"
#include "PD_PHY.H"
#include "PD_PROT.H"
#include "CH9445F.h"
#include "PWM.H"
#include "USBAudio.H"

/********************************************************************************
* Function Name  : main
* Description    : 主循环
* Input          : None
* Output         : None
* Return         : None
********************************************************************************/ 

#define CC1 CC1_CTRL
#define CC2 CC2_CTRL
#define UPD_USE_CC1 UPD_CC_CTRL1
#define UPD_USE_CC2 UPD_CC_CTRL2

#define BLEN_BANK 1
#define BLEN_PIN  4
#define PWM_BANK  1
#define PWM_PIN   5
#define PWM_CH0 0x1

xdata UINT8 cc_flip = 0;
xdata UINT8 now_hpd = 0, last_hpd = 0;
#define UPD_CC_CTRL1 (UPD_CTRL &= ~bPD_CC_SEL)
#define UPD_CC_CTRL2 (UPD_CTRL |= bPD_CC_SEL)
#define CC_HIGH(cc) (cc & bCC_CMPO)
#define CC_LOW(cc)  (!CC_HIGH(cc))

void main( void ) 
{
	UINT8 cc_dis_cnt = 0;

	CfgFsys( );							                                        /* 24MHz */
	mInitSTDIO( );						                                        /* UART初始化 */
	PD_PHY_Stat.PortDataRole = 0;
	CH9445F_Init( );
	// PI3DPX1203B_Init( );
	PD_PHY_Init( );

	SET_PUSH_PULL(BLEN);
	// SET_PUSH_PULL(PWM);
	PIN_VALUE(BLEN_BANK, BLEN_PIN) = 1;
	// PIN_VALUE(PWM_BANK, PWM_PIN) = 1;

	SetPWM8Bit( );
    SetPWMClkDiv( 8 );
    SetPWMCycle_H( 0 );
    SetPWMCycle_L( 150 );
    PWM0OutPolarHighAct();
    SetPWM0Dat( 15 );
    PWM_SEL_CHANNEL( PWM_CH0, Enable );
#ifdef PWM_INTERRUPT
    PWMInterruptEnable( );
#endif
	InitUSB_Device();

	mDelaymS( 10 );
	printf("CH543D %s (Version %s %s)\r\n", PD_PHY_Stat.PortDataRole ? "Source[Error]" : "Sink", __DATE__, __TIME__);
	
	while( 1 ) 
    {					
        /* 检测设备接入 */
		if (CC_HIGH(CC2) && CC_LOW(CC1)) {
			cc_flip = 1;
			break;
		}
		if (CC_HIGH(CC1) && CC_LOW(CC2)) {
			cc_flip = 0;
			break;
		}
		mDelaymS( 5 );
	}
	
	if (cc_flip) {
		UPD_USE_CC2;
	} else {
		UPD_USE_CC1;
	}

	printf("type-c attached, cc_flip=%d\n", (int)cc_flip);
	PD_PHY_Stat.status = PD_ATTACHED;
	
	UPD_CTRL |= bPD_DMA_EN;		//启动PD DMA
	PD_PHY_RX_INIT( );			//PD进入接收状态
	IE_USBPD = 1;				//开启中断
	EA = 1;

	// PD_PROT_HANDLE();
	
	while (cc_dis_cnt < 100) {
		if (CC_LOW(CC1) && CC_LOW(CC2)) {
			cc_dis_cnt++;
		} else {
			cc_dis_cnt = 0;
		}
		
		now_hpd = DP_GetHPD() ? 1 : 0;
		if ((now_hpd != last_hpd) && (PD_PHY_Stat.status == PD_DP_ACTIVE)) {
			PD_PROT_HANDLE();
			printf("HPD change: %d -> %d\n", (int)last_hpd, (int)now_hpd);
		}
		last_hpd = now_hpd;
		
		if (AudioPending) {
            AudioPending = 0;
            PIN_VALUE(BLEN_BANK, BLEN_PIN) = AudioMute ? 0 : 1;
            SetPWM0Dat((UINT16)AudioVolumePercent() * 150 / 100);
            printf("Audio update: volume=%d/100 mute=%d\n", (UINT16)AudioVolumePercent( ), (UINT16)AudioMute );
        }
		
		CH9445F_Apply();
		mDelaymS( 10 );
	}

	printf("type-c disconnected\n");
	mDelaymS( 10 );
	CH543SoftReset();
	while (1);
}


