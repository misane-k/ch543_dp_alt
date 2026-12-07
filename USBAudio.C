/********************************** (C) COPYRIGHT *******************************
* File Name          : USBAudio.C
* Author             : WCH
* Version            : V1.0
* Date               : 2022/01/13
* Description        : USB Audio Control设备，仅实现音量和静音控制，不传输音频数据
*********************************************************************************
* Copyright (c) 2021 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
********************************************************************************/


/******************************************************************************/
/* 头文件包含 */
#include "DEBUG.H"
#include "USBAudio.H"
#define printf (void*)

/******************************************************************************/
/* 常、变量定义 */
#define THIS_ENDP0_SIZE         64
#define AUDIO_AC_INTERFACE      0
#define AUDIO_FEATURE_UNIT      2
#define AUDIO_CONTROL_MUTE      0x01
#define AUDIO_CONTROL_VOLUME    0x02
#define AUDIO_GET_CUR           0x81
#define AUDIO_GET_MIN           0x82
#define AUDIO_GET_MAX           0x83
#define AUDIO_GET_RES           0x84
#define AUDIO_SET_CUR           0x01
#pragma NOAREGS

/* EP0缓冲区，必须是偶地址 */
UINT8X  Ep0Buffer[ MIN( 64, THIS_ENDP0_SIZE + 2 ) ] _at_ 0x0000;
UINT8X  Ep1Buffer[ 64 + 2 ] _at_ MIN( 64, THIS_ENDP0_SIZE + 2 );

volatile UINT8 AudioPending = 0;
static UINT8   Ready, UsbConfig;
UINT8   AudioMute = 0;
short   AudioVolume = 0;
static UINT8   AudioInterfaceAlt = 0;
static UINT8 AudioControlSelector;
static UINT8 AudioControlChannel;
static UINT8 AudioControlData[ 2 ];

#define UsbSetupBuf     ( (PUSB_SETUP_REQ)Ep0Buffer )

UINT8 AudioVolumePercent( void )
{
	long volumeOffset;

	volumeOffset = (long)AudioVolume + 8192L;
	if( volumeOffset <= 0L ) return 0;
	if( volumeOffset >= 8192L ) return 100;
	return (UINT8)( ( volumeOffset * 100L ) / 8192L );
}

/******************************************************************************/
/* USB设备描述符 */
UINT8C DevDesc[ ] = 
{
    0x12, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, THIS_ENDP0_SIZE,
    0x86, 0x1A, 0x10, 0xE0, 0x00, 0x00, 0x01, 0x02,
    0x00, 0x01
};

/******************************************************************************/
/******************************************************************************/
/* USB配置描述符 */
UINT8C CfgDesc[ ] =
{
	0x09, 0x02, 0x6B, 0x00, 0x02, 0x01, 0x00, 0x80, 0x32,                       /* 配置描述符 */
	0x09, 0x04, AUDIO_AC_INTERFACE, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00,         /* Audio Control接口 */
	0x09, 0x24, 0x01, 0x00, 0x01, 0x27, 0x00, 0x01, 0x01,                       /* AC Header */
	0x0C, 0x24, 0x02, 0x01, 0x01, 0x01, 0x00, 0x01, 0x04, 0x00, 0x00, 0x00,     /* Input Terminal, mono */
	0x09, 0x24, 0x06, AUDIO_FEATURE_UNIT, 0x01, 0x01, 0x03, 0x03, 0x00,         /* Feature Unit: Mute + Volume */
	0x09, 0x24, 0x03, 0x03, 0x01, 0x03, 0x00, 0x02, 0x00,                       /* Speaker Output Terminal */
	0x09, 0x04, 0x01, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00,                       /* Audio Streaming alt 0 */
	0x09, 0x04, 0x01, 0x01, 0x01, 0x01, 0x02, 0x00, 0x00,                       /* Audio Streaming alt 1 */
	0x07, 0x24, 0x01, 0x01, 0x01, 0x01, 0x00,                               /* AS General, PCM */
	0x0B, 0x24, 0x02, 0x01, 0x01, 0x02, 0x10, 0x01, 0x80, 0x3E, 0x00,           /* 16 kHz, mono, 16-bit */
	0x07, 0x05, 0x01, 0x01, 0x20, 0x00, 0x01,                               /* Isochronous OUT, 32 bytes/frame */
	0x07, 0x25, 0x01, 0x00, 0x00, 0x00, 0x00                              /* Class-specific endpoint */
};

/*****************************************************************************************/
/* 语言字符串描述符 */
UINT8C  MyLangDescr[ ] = { 0x04, 0x03, 0x09, 0x04 };

/*****************************************************************************************/
/* 厂商字符串描述符 */
UINT8C  MyManuInfo[ ] = { 0x0E, 0x03, 'w', 0, 'c', 0, 'h', 0, '.', 0, 'c', 0, 'n', 0 };

/*****************************************************************************************/
/* 产品字符串描述符 */
UINT8C  MyProdInfo[ ] = { 0x0C, 0x03, 'C', 0, 'H', 0, '5', 0, '4', 0, '3', 0 };

/*******************************************************************************
* Function Name  : USB_DeviceInterrupt
* Description    : USB中断服务程序
* Input          : None
* Output         : None
* Return         : None
*******************************************************************************/
void USB_DeviceInterrupt( void ) interrupt INT_NO_USB using 1	
{
	UINT8	errflag;
	UINT16  len;
	static	UINT8	SetupReqCode;
    static	UINT16	SetupLen;
	static	PUINT8	pDescr;

	if( UIF_TRANSFER )                                                          /* USB传输完成 */
    {
USB_DevIntNext:      
		switch( USB_INT_ST & ( bUIS_SETUP_ACT | MASK_UIS_TOKEN | MASK_UIS_ENDP ) )  /* 分析操作令牌和端点号 */
        {
			case UIS_TOKEN_OUT | 1:                                             /* Audio Streaming数据，接收后丢弃 */
			case bUIS_SETUP_ACT | UIS_TOKEN_OUT | 1:
				if( U_TOG_OK ) UEP1_CTRL ^= bUEP_R_TOG;
				break;
			case UIS_TOKEN_IN | 0:                                              /* endpoint 0# IN */
			case bUIS_SETUP_ACT | UIS_TOKEN_IN | 0:
				switch( SetupReqCode )
                {
					case USB_GET_DESCRIPTOR:
					case AUDIO_GET_CUR:
						len = SetupLen >= THIS_ENDP0_SIZE ? THIS_ENDP0_SIZE : SetupLen;  /* 本次传输长度 */
						memcpy( Ep0Buffer, pDescr, len );                       /* 加载上传数据 */
						SetupLen -= len;
						pDescr += len;
						UEP0_T_LEN = len;
						UEP0_CTRL ^= bUEP_T_TOG;                                /* 翻转 */
						break;
					case USB_SET_ADDRESS:
						USB_DEV_AD = USB_DEV_AD & bUDA_GP_BIT | SetupLen;
						UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
						break;
					default:
                        /* 状态阶段完成中断或者是强制上传0长度数据包结束控制传输 */
						UEP0_T_LEN = 0; 
						UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
						break;
				}
				break;
			case UIS_TOKEN_OUT | 0:                                             /* endpoint 0# OUT */
			case bUIS_SETUP_ACT | UIS_TOKEN_OUT | 0:
				len = USB_RX_LEN;
				if( SetupReqCode == AUDIO_SET_CUR && len >= 1 )
				{
					if( AudioControlChannel == 0 && AudioControlSelector == AUDIO_CONTROL_MUTE )
					{
						AudioMute = Ep0Buffer[ 0 ] ? 1 : 0;
						printf( "Audio mute=%d\n", (UINT16)AudioMute );
						AudioPending = 1;
					}
					else if( AudioControlChannel == 0 && AudioControlSelector == AUDIO_CONTROL_VOLUME && len >= 2 )
					{
						AudioVolume = (short)( ( (UINT16)Ep0Buffer[ 1 ] << 8 ) | Ep0Buffer[ 0 ] );
						printf( "Audio volume=%d/100\n", (UINT16)AudioVolumePercent( ) );
						AudioPending = 1;
					}
				}
				UEP0_CTRL ^= bUEP_R_TOG;                                        /* 同步标志位翻转 */
				break;
			default:
				if( ( USB_INT_ST & ( bUIS_SETUP_ACT | MASK_UIS_TOKEN ) ) == ( bUIS_SETUP_ACT | UIS_TOKEN_FREE ) )  /* endpoint 0# SETUP */
                {
					UEP0_CTRL = bUEP_R_TOG | bUEP_T_TOG | UEP_R_RES_NAK | UEP_T_RES_NAK; 
					SetupLen = ( (UINT16)UsbSetupBuf->wLengthH << 8 ) + UsbSetupBuf->wLengthL;    /* 默认为成功并且上传0长度 */
					SetupReqCode = UsbSetupBuf->bRequest;
					len = 0;                                                    /* 默认为成功并且上传0长度 */
                    errflag = 0;
					if( ( UsbSetupBuf->bRequestType & USB_REQ_TYP_MASK ) != USB_REQ_TYP_STANDARD )
                    {  
						switch( SetupReqCode )
                        {							 
							case AUDIO_GET_CUR:
							case AUDIO_GET_MIN:
							case AUDIO_GET_MAX:
							case AUDIO_GET_RES:
								if( UsbSetupBuf->wIndexH == AUDIO_FEATURE_UNIT && UsbSetupBuf->wIndexL == AUDIO_AC_INTERFACE )
								{
									AudioControlSelector = UsbSetupBuf->wValueH;
									AudioControlChannel = UsbSetupBuf->wValueL;
									if( AudioControlSelector == AUDIO_CONTROL_MUTE && SetupLen >= 1 )
									{
										if( SetupReqCode != AUDIO_GET_CUR ) errflag = 0xFF;
										AudioControlData[ 0 ] = AudioMute;
										pDescr = AudioControlData;
										len = 1;
									}
									else if( AudioControlSelector == AUDIO_CONTROL_VOLUME && SetupLen >= 2 )
									{
										if( SetupReqCode == AUDIO_GET_MIN )
										{
											AudioControlData[ 0 ] = 0x00;
											AudioControlData[ 1 ] = 0xE0;
										}
										else if( SetupReqCode == AUDIO_GET_MAX )
										{
											AudioControlData[ 0 ] = 0x00;
											AudioControlData[ 1 ] = 0x00;
										}
										else if( SetupReqCode == AUDIO_GET_RES )
										{
											AudioControlData[ 0 ] = 0x00;
											AudioControlData[ 1 ] = 0x01;
										}
										else
										{
											AudioControlData[ 0 ] = (UINT8)AudioVolume;
											AudioControlData[ 1 ] = (UINT8)( AudioVolume >> 8 );
										}
										pDescr = AudioControlData;
										len = 2;
									}
									else errflag = 0xFF;
								}
								else errflag = 0xFF;
								break;
							case AUDIO_SET_CUR:
								if( UsbSetupBuf->wIndexH == AUDIO_FEATURE_UNIT && UsbSetupBuf->wIndexL == AUDIO_AC_INTERFACE &&
									( UsbSetupBuf->wValueH == AUDIO_CONTROL_MUTE || UsbSetupBuf->wValueH == AUDIO_CONTROL_VOLUME ) )
								{
									AudioControlSelector = UsbSetupBuf->wValueH;
									AudioControlChannel = UsbSetupBuf->wValueL;
								}
								else errflag = 0xFF;
								break;
							default:
								errflag = 0xFF;                                   /* 命令不支持 */
								break;
						}
						if(SetupLen > len)
						{
							SetupLen = len;                                     /* 限制总长度 */
						}
						len = SetupLen >= THIS_ENDP0_SIZE ? THIS_ENDP0_SIZE : SetupLen;     /* 本次传输长度 */
						memcpy( Ep0Buffer, pDescr, len );                                   /* 加载上传数据 */
						SetupLen -= len;
						pDescr += len;
					}
					else                                                        /* 标准请求	*/
                    {					
						switch( SetupReqCode )                                  /* 请求码 */
                        {
							case USB_GET_DESCRIPTOR:
								switch( UsbSetupBuf->wValueH )
                                {
									case 1:                                     /* 设备描述符 */
										pDescr = (PUINT8)( &DevDesc[ 0 ] );
										len = sizeof( DevDesc );
										break;
									case 2:                                     /* 配置描述符 */
										pDescr = (PUINT8)( &CfgDesc[ 0 ] );
										len = sizeof( CfgDesc );
										break;
									case 3:                                     /* 字符串描述符 */
										switch( UsbSetupBuf->wValueL )
                                        {
											case 1:
												pDescr = (PUINT8)( &MyManuInfo[ 0 ] );
												len = sizeof( MyManuInfo );
												break;
											case 2:
												pDescr = (PUINT8)( &MyProdInfo[ 0 ] );
												len = sizeof( MyProdInfo );
												break;
											case 0:
												pDescr = (PUINT8)( &MyLangDescr[ 0 ] );
												len = sizeof( MyLangDescr );
												break;
											default:
												errflag = 0xFF;                   /* 不支持的字符串描述符 */
												break;
										}
										break;
									default:
										errflag = 0xFF;                           /* 不支持的描述符类型 */
										break;
								}
								if( SetupLen > len ) SetupLen = len;            /* 限制总长度 */
								len = SetupLen >= THIS_ENDP0_SIZE ? THIS_ENDP0_SIZE : SetupLen;     /* 本次传输长度 */
								memcpy( Ep0Buffer, pDescr, len );               /* 加载上传数据 */
								SetupLen -= len;
								pDescr += len;
								break;
							case USB_SET_ADDRESS:
								SetupLen = UsbSetupBuf->wValueL;                /* 暂存USB设备地址 */
								break;
							case USB_GET_CONFIGURATION:
								Ep0Buffer[ 0 ] = UsbConfig;
								if( SetupLen >= 1 ) len = 1;
								break;
							case USB_SET_CONFIGURATION:
								UsbConfig = UsbSetupBuf->wValueL;
								if( UsbConfig ) Ready = 1;									
								break;
							case USB_SET_INTERFACE:
								if( UsbSetupBuf->wIndexL == 1 && UsbSetupBuf->wValueL <= 1 )
								{
									AudioInterfaceAlt = UsbSetupBuf->wValueL;
								}
								else errflag = 0xFF;
								break;
							case USB_CLEAR_FEATURE:
								if( ( UsbSetupBuf->bRequestType & USB_REQ_RECIP_MASK ) == USB_REQ_RECIP_ENDP )      /* 端点 */
                                { 
									switch( UsbSetupBuf->wIndexL )
                                    {
										case 0x82:
											UEP2_CTRL = UEP2_CTRL & ~ ( bUEP_T_TOG | MASK_UEP_T_RES ) | UEP_T_RES_NAK;
											break;
										case 0x02:
											UEP2_CTRL = UEP2_CTRL & ~ ( bUEP_R_TOG | MASK_UEP_R_RES ) | UEP_R_RES_ACK;
											break;
										case 0x81:
											UEP1_CTRL = UEP1_CTRL & ~ ( bUEP_T_TOG | MASK_UEP_T_RES ) | UEP_T_RES_NAK;
											break;
										case 0x01:
											UEP1_CTRL = UEP1_CTRL & ~ ( bUEP_R_TOG | MASK_UEP_R_RES ) | UEP_R_RES_ACK;
											break;
										default:
											errflag = 0xFF;                       /* 不支持的端点 */
											break;
									}
								}
								else errflag = 0xFF;                              /* 不是端点不支持 */
								break;
							case USB_SET_FEATURE:                               /* Set Feature */
								if( ( UsbSetupBuf->bRequestType & 0x1F ) == 0x00)       /* 设置设备 */
								{
									if( ( ( (UINT16)UsbSetupBuf->wValueH << 8 ) | UsbSetupBuf->wValueL ) == 0x01)
									{
										if( CfgDesc[ 7 ] & 0x20 )
										{
                                                                                /* 设置唤醒使能标志 */
										}
										else
										{
											errflag = 0xFF;                       /* 操作失败 */
										}
									}
									else
									{
										errflag = 0xFF;                           /* 操作失败 */
									}
								}
								else if( ( UsbSetupBuf->bRequestType & 0x1F ) == 0x02 )   /* 设置端点 */
								{
									if( ( ( (UINT16)UsbSetupBuf->wValueH << 8) | UsbSetupBuf->wValueL) == 0x00 )
									{
										switch( ( (UINT16)UsbSetupBuf->wIndexH << 8) | UsbSetupBuf->wIndexL )
                                        {
											case 0x82:
												UEP2_CTRL = UEP2_CTRL & (~bUEP_T_TOG) | UEP_T_RES_STALL;    /* 设置端点2 IN STALL */
												break;
											case 0x02:
												UEP2_CTRL = UEP2_CTRL & (~bUEP_R_TOG) | UEP_R_RES_STALL;    /* 设置端点2 OUT STALL */
												break;
											case 0x81:
												UEP1_CTRL = UEP1_CTRL & (~bUEP_T_TOG) | UEP_T_RES_STALL;    /* 设置端点1 IN STALL */
												break;
											default:
												errflag = 0xFF;                   /* 操作失败 */
												break;
										}
									}
									else
									{
										errflag = 0xFF;                           /* 操作失败 */
									}
								}
								else
								{
									errflag = 0xFF;                               /* 操作失败 */
								}
								break;
							case USB_GET_INTERFACE:
								Ep0Buffer[ 0 ] = UsbSetupBuf->wIndexL == 1 ? AudioInterfaceAlt : 0x00;
								if( SetupLen >= 1 ) len = 1;
								break;
							case USB_GET_STATUS:
								Ep0Buffer[ 0 ] = 0x00;
								Ep0Buffer[ 1 ] = 0x00;
								if( SetupLen >= 2 ) len = 2;
								else len = SetupLen;
								break;
							default:
								errflag = 0xFF;                                   /* 操作失败 */
								printf("ErrEp0ReqCode=%02X\n",(UINT16)SetupReqCode);
								break;
						}
					}
					if( errflag == 0xFF )                                         /* 操作失败 */
                    {
						UEP0_CTRL = bUEP_R_TOG | bUEP_T_TOG | UEP_R_RES_STALL | UEP_T_RES_STALL;    /* STALL */
					}
					else if(len <= THIS_ENDP0_SIZE)                             /* 上传数据或者状态阶段返回0长度包 */
                    {
						UEP0_T_LEN = len;
						UEP0_CTRL = bUEP_R_TOG | bUEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_ACK;        /* 默认数据包是DATA1 */
					}
					else                                                        /* 下传数据或其它 */
                    {
                        /* 虽然尚未到状态阶段，但是提前预置上传0长度数据包以防主机提前进入状态阶段 */
						UEP0_T_LEN = 0;
						UEP0_CTRL = bUEP_R_TOG | bUEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_ACK;        /* 默认数据包是DATA1 */
					}
					break;
				}
				else {
					printf("ErrEndpInt\n");
					break;
				}
		}
		UIF_TRANSFER = 0;                                                       /* 清中断标志 */
	}
	else if( UIF_BUS_RST )                                                      /* USB总线复位 */
    {
		printf("rst\n");                                                        /*  睡眠状态 */
		UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
		UEP1_CTRL = UEP_R_RES_ACK;
		USB_DEV_AD = 0x00;
		UIF_SUSPEND = 0;
		UIF_TRANSFER = 0;
		Ready = 0;
		UIF_BUS_RST = 0;                                                        /* 清中断标志 */
	}
	else if( UIF_SUSPEND )                                                      /* USB总线挂起/唤醒完成 */
    {
		UIF_SUSPEND = 0;
		if(USB_MIS_ST & bUMS_SUSPEND)                                           /* 挂起 */
        {
			printf("sleep\n");                                                  /* 睡眠状态 */
		}
		else{                                                                   /* 唤醒 */
            printf("weak\n");                                                   /* 睡眠状态 */
			
		}
	}
	else                                                                        /* 意外的中断,不可能发生的情况 */
    {
		printf("UnknownERR\n");
		USB_INT_FG = 0xFF;                                                      /* 清中断标志 */
	}
	if( UIF_TRANSFER ) goto USB_DevIntNext;
	
}

/*******************************************************************************
* Function Name  : InitUSB_Device
* Description    : 初始化USB设备
* Input          : None
* Output         : None
* Return         : None
*******************************************************************************/
/*--------------------------------------------------------------
          | bUDP_PUE | bUDM_PUE | bUD_LOW_SPEED | bUC_LOW_SPEED
Low  Speed|    0     |    1     |       1       |       1        
Full Speed|    1     |    0     |       0       |       0
---------------------------------------------------------------*/
void InitUSB_Device( void )  
{
	IE_USB = 0;
	
	USB_CTRL = 0x00;                                                            /* 先设定模式 */
	UEP4_1_MOD = bUEP1_RX_EN;                                                   /* 音频等时OUT端点 */
	UEP0_DMA_L = Ep0Buffer;
	UEP1_DMA_L = Ep1Buffer;
	USB_DEV_AD = 0x00;
	USB_PULL = 0x00;                                                            /* 禁止DP/DM下拉电阻 */
	UDEV_CTRL &= ~bUD_LOW_SPEED;                                                /* 选择全速12M模式，默认方式 */
	USB_CTRL &= ~bUC_LOW_SPEED;
    USB_PULL = bUDP_PUE;                                                        /* Full Speed */
	USB_CTRL |= bUC_DEV_EN | bUC_INT_BUSY;                                      /* 启动USB设备及DMA，在中断期间中断标志未清除前自动返回NAK */
	UDEV_CTRL |= bUD_PORT_EN;                                                   /* 允许USB端口 */
	USB_INT_FG = 0xFF;                                                          /* 清中断标志 */
	USB_INT_EN = bUIE_SUSPEND | bUIE_TRANSFER | bUIE_BUS_RST;
	IE_USB = 1;
}
