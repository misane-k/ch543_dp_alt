/********************************** (C) COPYRIGHT *******************************
* File Name          : PD_PORT.C
* Author             : WCH
* Version            : V1.0
* Date               : 2022/04/28
* Description        : 
*********************************************************************************
* Copyright (c) 2021 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
********************************************************************************/


/*******************************************************************************/
/* 头文件包含 */
#include <stdio.h>
#include "CH543.H"
#include "DEBUG.H"
#include "PD_PHY.H"
#include "PD_PROT.H"
#include "CH9445F.h"

/*******************************************************************************/
/* 全局变量定义 */
_Union_Fixed	*Fixed;
// #define debug_printf printf
#define debug_printf (void*)

/********************************************************************************
* Function Name  : PD_PROT_HANDLE
* Description    : PD 协议层消息处理，此时已经生成了GoodCRC消息但未发送，
					所以此处生成的消息需要设定发送延时
* Input          : None
* Output         : None
* Return         : None
********************************************************************************/ 

static UINT32 Swap32(UINT32 value) {
    UINT32 result;
    UINT8 *source;
    UINT8 *target;

    source = (UINT8 *)&value;
    target = (UINT8 *)&result;

    target[0] = source[3];
    target[1] = source[2];
    target[2] = source[1];
    target[3] = source[0];

    return result;
}

static void SendCtrlMsg(UINT8 MsgType, UINT8 RetryCount) {
    Header = PD_TX_BUF;

    HeaderAutoFill();
    Header->Struct.NDO = 0;
    Header->Struct.MsgType = MsgType;

    PD_PHY_Stat.RetryCnt = RetryCount;
    PD_PHY_Stat.MsgCnt = 4;
    PD_PHY_Stat.MsgLen = 2;
}

static void SendDataMsg(UINT8 MsgType, UINT8 RetryCount, UINT32 Data) {
    Header = PD_TX_BUF;
    Fixed = &PD_TX_BUF[2];

    HeaderAutoFill();
    Header->Struct.NDO = 1;
    Header->Struct.MsgType = MsgType;
    Fixed->Data = Swap32(Data);

    PD_PHY_Stat.RetryCnt = RetryCount;
    PD_PHY_Stat.MsgCnt = 4;
    PD_PHY_Stat.MsgLen = 6;
}

static xdata UINT32 response[4];
static void SendVDM(UINT8 RetryCount, UINT8 ObjectCount, UINT32 *Objects) {
    UINT8 index;

    Header = PD_TX_BUF;
	Fixed = &PD_TX_BUF[2];
    HeaderAutoFill();

    Header->Struct.NDO = ObjectCount;
    Header->Struct.MsgType = VDef;

    for (index = 0; index < ObjectCount; index++) {
        (&Fixed->Data)[index] = Swap32(Objects[index]);
    }

    PD_PHY_Stat.RetryCnt = RetryCount;
    PD_PHY_Stat.MsgCnt = 4;
    PD_PHY_Stat.MsgLen = 2 + ObjectCount * 4;
}

static xdata UINT8 dp_pin_assignment;


	// 局部变量
	xdata UINT32 data2, data6;
	xdata UINT16 voltage, current;
	xdata UINT8 pdo_type;
	xdata UINT16 svid;
    xdata UINT8 command;
    xdata UINT8 mode_index;

void PD_PROT_HANDLE( void ) {

	PD_PHY_Stat.MsgCnt = 0;
	Header = PD_RX_BUF;
	Fixed = &PD_RX_BUF[2];
	
	switch (PD_PHY_Stat.status) {
		// case PD_ATTACHED:
		// 	SendCtrlMsg(GetSrcCap, 3);
		// 	PD_PHY_Stat.status = PD_WAIT_SOURCE_CAP;
		// 	return;
		case PD_DP_ATTENTION:
		case PD_DP_ACTIVE:
			response[0] = VDM_HDR(VDM_SVID_DP, VDM_CMDT_INIT, VDM_ATTENTION);
			response[1] = DP_STATUS_CONNECTION_UFP_D | DP_STATUS_ENABLED |
                  DP_STATUS_PREFER_MULTI_FUNC | DP_STATUS_HPD_IRQ;
			if (DP_GetHPD()) response[1] |= DP_ATTN_HPD_STATE;
			// response[1] |= DP_ATTN_HPD_STATE;
			SendVDM(3, 2, response);
			PD_PHY_Stat.status = PD_DP_ACTIVE;
			debug_printf("[snk] active, HPD: %d\n", (int)DP_GetHPD());
			return;
		default:
			break;
	}

	debug_printf("[snk] NDO: %d, msgtype: %x\n", (int)Header->Struct.NDO, (int)Header->Struct.MsgType);
	if( Header->Struct.Extended == 1 ) {
		// Extended Message
		return;
    }

	if( Header->Struct.NDO ) {
        /* Data Message */
		switch( Header->Struct.MsgType ) {
			case SRCCap:
				data2 = Swap32(Fixed->Data);
				voltage = ((data2 >> 10) & 0x3FF) * 50;
				current = (data2 & 0x3FF) * 10;
				pdo_type = (UINT8)((data2 >> 30) & 0x03);
				debug_printf("[sink] voltage: %d mV, current: %d mA, pdo_type: %d\n", (int)voltage, (int)current, (int)pdo_type);

				// 认为是 Fixed Supply PD
				SendDataMsg(Request, 3, (1UL << 28) | (20 << 10) | (current / 10) );
				break;
			case VDef:
			 	data2 = Swap32(Fixed->Data);
				if (!(data2 & VDM_STRUCTURED) || (data2 & VDM_CMDT_MASK) != VDM_CMDT_INIT) {
					break;
				}

				svid = (UINT16)(data2 >> 16);
				command = (UINT8)(data2 & VDM_CMD_MASK);
				mode_index = (UINT8)((data2 >> 8) & 0x07);

				if (/*svid == VDM_SVID_DISCOVERY &&*/ command == VDM_DISC_ID) {
					response[0] = VDM_HDR(svid, VDM_CMDT_ACK, command);
					response[1] = 0x1A860000UL;
					response[2] = 0x00000000UL;
					response[3] = 0x00000000UL;
					// FIXME: 超过3个会栈溢出
					SendVDM(3, 3, response);
					break;
				}

				if (/*svid == VDM_SVID_DISCOVERY &&*/ command == VDM_DISC_SVID) {
					response[0] = VDM_HDR(svid, VDM_CMDT_ACK, command);
					response[1] = VDM_SVID_LIST_DP;
					SendVDM(3, 2, response);
					break;
				}

				if (svid == VDM_SVID_DP && command == VDM_DISC_MODE) {
					response[0] = VDM_HDR(svid, VDM_CMDT_ACK, command);
					response[1] = DP_MODE_UFP_D_USB2;
					SendVDM(3, 2, response);
					break;
				}

				if (svid == VDM_SVID_DP && command == VDM_ENTER_MODE) {
					debug_printf("DP Enter Mode, mode_index=%u\n", (UINT16)mode_index);
					response[0] = VDM_HDR(svid, VDM_CMDT_ACK, command);
					SendVDM(3, 1, response);
					break;
				}

				if (svid == VDM_SVID_DP && command == VDM_DP_STATUS) {
					response[0] = VDM_HDR(svid, VDM_CMDT_ACK, command);
					response[1] = DP_STATUS_CONNECTION_UFP_D | DP_STATUS_ENABLED |
							DP_STATUS_PREFER_MULTI_FUNC;
					if (DP_GetHPD()) response[1] |= DP_STATUS_HPD_HIGH;
					SendVDM(3, 2, response);
					break;
				}

				if (svid == VDM_SVID_DP && command == VDM_DP_CONFIG) {
					data6 = Swap32((&Fixed->Data)[1]);

					if ((data6 & DP_CONFIG_SIGNALING) == 0 ||
						(data6 & 0x03UL) != DP_CONFIG_UFP_U_AS_UFP_D) {
						response[0] = VDM_HDR(svid, VDM_CMDT_NAK, command);
						SendVDM(3, 1, response);
						break;
					}

					dp_pin_assignment = (UINT8)((data6 & DP_CONFIG_PIN_MASK) >> 8);
					response[0] = VDM_HDR(svid, VDM_CMDT_ACK, command);

					if (dp_pin_assignment & (DP_PIN_A | DP_PIN_B)) {
						CH9445F_RequestMode(CH9445F_MODE_DP4, cc_flip);
					} else if (dp_pin_assignment & (DP_PIN_C | DP_PIN_D)) {
						CH9445F_RequestMode(CH9445F_MODE_DP2, cc_flip);
					} else {
						response[0] = VDM_HDR(svid, VDM_CMDT_NAK, command);
						SendVDM(3, 1, response);
						break;
					}

					PD_PHY_Stat.status = PD_DP_ATTENTION;
					SendVDM(3, 1, response);
					break;
				}

				response[0] = VDM_HDR(svid, VDM_CMDT_NAK, command);
				SendVDM(3, 1, response);
				break;
			
			default:
				break;
		}
	} else {
        /* Control Message */
		switch (Header->Struct.MsgType) {
			case GetSnkCap:
				SendDataMsg(SinkCap, 3, (100UL << 10) | 300UL);
				break;
			default:
				break;
		}
	}
}


void PD_PROT_HANDLE_SRC() {
	printf("error: handle_src not implemented\n");
}