/*******************************************************************************
 * CH9445F software I2C and high-speed MUX control
 ******************************************************************************/
#include "CH9445F.h"
#include "PD_PHY.H"
#include "DEBUG.H"

#define CH_SCL_BANK 1
#define CH_SCL_PIN 6
#define CH_SDA_BANK 1
#define CH_SDA_PIN 7
#define DP_HPD_BANK 3
#define DP_HPD_PIN 2

#define PI3DPX1203B_I2C_ADDR   0x7F
#define CH9445F_I2C_ADDR 0x58

// SRC:  RX1_RX, TX1_TX, RX2_LN0, TX2_LN1
// FLIP: RX2_RX, TX2_TX, RX1_LN0, TX1_LN1
// 注意：LNA/LNB需要放到CTRL1寄存器，LNC/LND需要放到CTRL2寄存器

#define CH9445F_CTRL1_SINK_DP2         ( 0 )
#define CH9445F_CTRL1_SINK_DP4         ( TX1_LNB | RX1_LNA )
#define CH9445F_CTRL2_SINK_DP4         ( TX2_LNC | RX2_LND )

#define CH9445F_CTRL1_SINK_DP2_FLIP    ( 0 )
#define CH9445F_CTRL1_SINK_DP4_FLIP    ( TX2_LNB | RX2_LNA )
#define CH9445F_CTRL2_SINK_DP4_FLIP    ( TX1_LNC | RX1_LND )


void CH9445F_Init( void ) {
    SET_OPEN_DRAIN(CH_SCL);
    SET_OPEN_DRAIN(CH_SDA);
    SET_INPUT(DP_HPD);

    CH9445F_RequestMode(CH9445F_MODE_DP4, 0);
    CH9445F_Apply();
}


#define debug_printf printf

static void CH9445F_SDA_High( void ) {
    CH_SDA_VALUE = 1;
}

static void CH9445F_SDA_Low( void ) {
    CH_SDA_VALUE = 0;
}

static void CH9445F_SCL_High( void ) {
    CH_SCL_VALUE = 1;
}

static void CH9445F_SCL_Low( void ) {
    CH_SCL_VALUE = 0;
}

void DP_SetHPD(UINT8 level) {
    DP_HPD_VALUE = level ? 1 : 0;
    // debug_printf("SetHPD=%u\r\n", (UINT16)level);
}

bit DP_GetHPD() {
    // debug_printf("GetHPD=%u\r\n", (UINT16)DP_HPD_VALUE);
    return DP_HPD_VALUE ? 1 : 0;
}

static void CH9445F_Start( void )
{
    CH9445F_SDA_High( );
    CH9445F_SCL_High( );
    mDelayuS( 5 );
    CH9445F_SDA_Low( );
    mDelayuS( 5 );
    CH9445F_SCL_Low( );
}

static void CH9445F_Stop( void )
{
    CH9445F_SDA_Low( );
    CH9445F_SCL_High( );
    mDelayuS( 5 );
    CH9445F_SDA_High( );
    mDelayuS( 5 );
}

static UINT8 I2C_WriteByte( UINT8 value )
{
    UINT8 bitIndex;
    UINT8 ack;

    for( bitIndex = 0; bitIndex < 8; bitIndex++ )
    {
        if( value & 0x80 ) CH9445F_SDA_High( );
        else CH9445F_SDA_Low( );
        CH9445F_SCL_High( );
        mDelayuS( 5 );
        CH9445F_SCL_Low( );
        mDelayuS( 5 );
        value <<= 1;
    }

    CH9445F_SDA_High( );
    CH9445F_SCL_High( );
    mDelayuS( 5 );
    ack = CH_SDA_VALUE ? 0 : 1;
    CH9445F_SCL_Low( );
    mDelayuS( 5 );
    return ack;
}

static UINT8 I2C_ReadByte( void )
{
    UINT8 bitIndex;
    UINT8 value;

    value = 0;
    CH9445F_SDA_High( );
    for( bitIndex = 0; bitIndex < 8; bitIndex++ )
    {
        value <<= 1;
        CH9445F_SCL_High( );
        mDelayuS( 5 );
        if( CH_SDA_VALUE ) value |= 1;
        CH9445F_SCL_Low( );
        mDelayuS( 5 );
    }
    return value;
}

static void I2C_WriteNack( void )
{
    CH9445F_SDA_High( );
    CH9445F_SCL_High( );
    mDelayuS( 5 );
    CH9445F_SCL_Low( );
    mDelayuS( 5 );
}
UINT8 I2C_WriteReg( UINT8 addr, UINT8 reg, UINT8 value )
{
    UINT8 result;

    CH9445F_Start( );
    result = I2C_WriteByte( ( addr << 1 ) | 0 );
    if( result ) result = I2C_WriteByte( reg );
    if( result ) result = I2C_WriteByte( value );
    CH9445F_Stop( );
    return result;
}

UINT8 I2C_ReadReg( UINT8 addr, UINT8 reg )
{
    UINT8 result;
    UINT8 value;

    value = 0xFF;
    CH9445F_Start( );
    result = I2C_WriteByte( ( addr << 1 ) | 0 );
    if( result ) result = I2C_WriteByte( reg );
    if( result )
    {
        CH9445F_Start( );
        result = I2C_WriteByte( ( addr << 1 ) | 1 );
    }
    if( result )
    {
        value = I2C_ReadByte( );
        I2C_WriteNack( );
    }
    CH9445F_Stop( );
    return value;
}

#define I2C_VerifyReg(addr, reg, expected)             \
    do {                                                   \
        UINT8 actual;                                      \
        actual = I2C_ReadReg(addr, reg);                   \
        if (actual != (UINT8)(expected)) {                 \
            printf("I2C[%02x] verify failed at %d: "       \
                   "reg=%02X value=%02X expect=%02X\r\n",  \
                   (UINT16)addr,                           \
                   (int)__LINE__,                          \
                   (UINT16)(reg),                          \
                   (UINT16)actual,                         \
                   (UINT16)(expected));                    \
            while (1);                                     \
        }                                                  \
    } while (0)

#if 0
UINT8 PI3DPX1203B_WriteAll(UINT8 *values)
{
    UINT8 i;
    UINT8 result;

    CH9445F_Start();
    result = I2C_WriteByte((PI3DPX1203B_I2C_ADDR << 1) | 0);
    for (i = 0; i < 7 && result; i++) {
        result = I2C_WriteByte(values[i]);
    }
    CH9445F_Stop();
    return result;
}

void PI3DPX1203B_ReadAll(UINT8 *values)
{
    UINT8 i;
    UINT8 result;

    CH9445F_Start();
    result = I2C_WriteByte((PI3DPX1203B_I2C_ADDR << 1) | 1);
    for (i = 0; i < 7 && result; i++) {
        values[i] = I2C_ReadByte();
        if (i + 1 < 7) {
            CH9445F_SDA_Low();
            CH9445F_SCL_High();
            mDelayuS(5);
            CH9445F_SCL_Low();
            mDelayuS(5);
        } else {
            I2C_WriteNack();
        }
    }
    CH9445F_Stop();
}


void PI3DPX1203B_Init( void ) {
    UINT8 ch;
    xdata UINT8 values[7];

    values[0] = 0x00;
    values[1] = 0x00;
    values[2] = 0x00;
    for (ch = 0; ch < 4; ch++) {
        values[ch + 3] = (0x0 << 4) | (0x2 << 2) | (0x1);
    }

    PI3DPX1203B_WriteAll(values);
    memset(values, 0xff, sizeof(values));
    PI3DPX1203B_ReadAll(values);

    debug_printf("ReDri RES0=%02X RES1=%02X CTRL=%02X\r\n",
        (UINT16)values[0],
        (UINT16)values[1],
        (UINT16)values[2]
    );
    debug_printf("ReDri CH0=%02X CH1=%02X CH2=%02X CH3=%02X\r\n",
        (UINT16)values[3],
        (UINT16)values[4],
        (UINT16)values[5],
        (UINT16)values[6]
    );
}
#endif

static xdata UINT8 mode;
static xdata UINT8 flip;
static xdata UINT8 pending;

void CH9445F_RequestMode(UINT8 req_mode, UINT8 req_flip) {
    mode = req_mode;
    flip = req_flip;
    pending = 1;
}

void CH9445F_Apply() {
    UINT8 ctrl0 = 0;
    UINT8 ctrl1 = 0;
    UINT8 ctrl2 = 0;

    if (!pending) return;
    if( mode == CH9445F_MODE_DP2 || mode == CH9445F_MODE_DP4 ) {
        ctrl0 = flip ? CH9445F_CTRL0_SBU_DIRECT : CH9445F_CTRL0_SBU_CROSS;
        ctrl1 = flip ? CH9445F_CTRL1_SINK_DP4_FLIP : CH9445F_CTRL1_SINK_DP4;
        ctrl2 = flip ? CH9445F_CTRL2_SINK_DP4_FLIP : CH9445F_CTRL2_SINK_DP4;
        if (mode == CH9445F_MODE_DP2) ctrl1 = flip ? CH9445F_CTRL1_SINK_DP2_FLIP : CH9445F_CTRL1_SINK_DP2;

        I2C_WriteReg( CH9445F_I2C_ADDR, CH9445F_REG_MUX_PDR, 0x00 );
        I2C_VerifyReg( CH9445F_I2C_ADDR, CH9445F_REG_MUX_PDR, 0x00 );
        I2C_WriteReg( CH9445F_I2C_ADDR, CH9445F_REG_MUX_CTLR, 0x00 );
        I2C_VerifyReg( CH9445F_I2C_ADDR, CH9445F_REG_MUX_CTLR, 0x00 );

        I2C_WriteReg( CH9445F_I2C_ADDR, CH9445F_REG_SYS_CTLR0, ctrl0 );
        I2C_VerifyReg( CH9445F_I2C_ADDR, CH9445F_REG_SYS_CTLR0, ctrl0 );
        I2C_WriteReg( CH9445F_I2C_ADDR, CH9445F_REG_SYS_CTLR1, ctrl1 );
        I2C_WriteReg( CH9445F_I2C_ADDR, CH9445F_REG_SYS_CTLR2, ctrl2 );
        I2C_VerifyReg( CH9445F_I2C_ADDR, CH9445F_REG_SYS_CTLR1, ctrl1 );
        I2C_VerifyReg( CH9445F_I2C_ADDR, CH9445F_REG_SYS_CTLR2, ctrl2 );
    }
    else
    {
        I2C_WriteReg( CH9445F_I2C_ADDR, CH9445F_REG_MUX_PDR, 0x01 );
        I2C_VerifyReg( CH9445F_I2C_ADDR, CH9445F_REG_MUX_PDR, 0x01 );
    }
    pending = 0;

    debug_printf("MUX mode=%u flip=%u\r\n", (UINT16)mode, (UINT16)flip);
    debug_printf("MUX ctrl0=%02X ctrl1=%02X ctrl2=%02X\r\n", (UINT16)ctrl0, (UINT16)ctrl1, (UINT16)ctrl2);
}
