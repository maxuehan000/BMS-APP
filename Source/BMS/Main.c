#define __MAIN_DEF__

#include "McuHal.h"
#include "user.h"
//#include "interface.h"
#include "key.h"
#include "AdcM.h"
#include "battercheck.h"
#include "discharge.h"
#include "charge.h"
#include "Balance.h"
#include "PowerCtrl.h"
#include "UartBW.h"
#include "BmsCtrl.h"
#include "multican.h"
#include "Calib.h"
#include "Interface.h"
#ifdef UART_CLIENT
#include "UartCT.h"
#endif
#ifdef AFE_MODEULE
#include "AfeModule.h"
#endif
#include "dataflash.h"
#include "soc.h"
#include "RGB.h"

#ifdef BOOTLOADER
#include "gotoboot.h"
#endif
#ifdef CAN_AND_PROTOCOL
#include "AND_CAN_PROTOCOL.h"
#endif

const char version[3] __attribute__((at(0x08003000))) = "0A";	// 版本号字符串固定烧录于 Flash 地址 0x08003000

extern volatile u32 Uart4RxIrqCnt;   /* UART4 接收中断计数（定义于 n32g45x_it.c），每收到1字节+1 */
extern volatile u8  Uart4RxDbgBuf[40];
extern volatile u8  Uart4RxDbgLen;

/*****************************************************************************
 函 数 名  : VarTimerReset
 功能描述  : 计时器复位
 输入参数  :
 返 回 值  :
*****************************************************************************/
void VarTimerReset(void)
{
	XRAM u8 i;

    BatError1Timer = 0;
    BatError2Timer = 0;
    BatError3Timer = 0;

    for(i = 0; i < CELL_NUM; i++)
    {
        DisUnderVolTimer[i] = 0;
    }

    DisOverCurTimer[0] = 0;
    DisOverCurTimer[1] = 0;
    DisOverCurTimer[2] = 0;
    DisOverCurTimer[3] = 0;

    ChgSecTimer = 0;
    ChgOverNtcDispSecTimer = 0;
    ChgOverVolTimer[0] = 0;
	ChgOverVolTimer[1] = 0;
    ChgOverVolReTimer[0] = 0;
    ChgOverVolReTimer[1] = 0;
    ChgOverCurTimer[0] = 0;
    ChgOverCurTimer[1] = 0;
    ChgOverCurTimer[2] = 0;
    ChgSmallCurTimer = 0;
    NtcDisTimer = 0;
    NtcDisReTimer = 0;
    NtcChgTimer = 0;
    NtcChgReTimer = 0;

#ifdef SOC_SUPPORT
    SocBaseTimer = 0;
#endif

}

/*****************************************************************************
 函 数 名  : SysVarInit
 功能描述  : 系统变量初始化
 输入参数  :
 返 回 值  :
*****************************************************************************/
void SysVarInit(void)
{
	XRAM u8 i;

    BatStatus.Bytes.DisProt = 0;
    BatStatus.Bytes.ChgProt = 0;
    BatStatus.Bytes.HardFault = 0;
    BatStatus.Bytes.InputState = 0;
    BatStatus.Bytes.BmsState = 0;

    for(i=0; i<CELL_NUM; i++)
    {
        BatData.Bat[i].Vol = 0;
    }
	BatData.Vcc = VDD_DESIGN_VOL;

    TimerBatFlag = 0;
//    TimerNtcFlag = 0;
    TimerDisFlag = 0;
    TimerChgFlag = 0;
    TimerKeyFlag = 0;
    TimerLedFlag = 0;
    TimerAdcFlag = 0;
    TimerMiscFlag = 0;
    TimerUartBWFlag = 0;
    TimerDataLogFlag = 0;
	TimerSocFlag = 0;
    TimerPowFlag = 0;
    TimerBmsFlag = 0;
    TimerSafeFlag = 0;

    FactoryTestMode = 0;

    VarTimerReset();
}

void TaskTickUpdate(void)
{
	static u8 TaskTick1ms = 0;
	u8 i,TickCnt;

	if (SysTickTimer == 0)
		return;

#ifdef OPA_COC_EN
	BatOpaCurUpdate();
#endif	

	__disable_irq();
	TickCnt = SysTickTimer;
	SysTickTimer -= TickCnt;
	__enable_irq();
	TaskTick1ms += TickCnt;

#ifdef SOC_SUPPORT
    SocBaseTimer += TickCnt;
#endif
#ifdef UART_CLIENT
    TimerUartCTFlag = 1;
#endif

#ifdef CAN_AND_PROTOCOL
	AndCanTimerCallBack(TickCnt);		// 1ms
#endif
	CanTimerCallBack(TickCnt);				// 1ms 
    // <10ms do none
    if (TaskTick1ms < TIMEBASE_LOOP)
    	return;
	TickCnt = TaskTick1ms / TIMEBASE_LOOP;
	TaskTick1ms -= (TickCnt*TIMEBASE_LOOP);

//  TimerNtcFlag = 1;
    TimerDisFlag = 1;
    TimerChgFlag = 1;
    TimerKeyFlag = 1;
    TimerDataLogFlag = 1;
    TimerLedFlag = 1;
    TimerAdcFlag = 1;
    TimerBatFlag = 1;
    TimerMiscFlag = 1;
    TimerBmsFlag = 1;
    TimerPowFlag = 1;
    TimerSafeFlag = 1;
    TimerUartBWFlag = 1;
#ifdef CAN_UPGRADE_BW
    UpgradeBwTimerCallBack(TickCnt);	// 10ms
#endif
#ifdef SOC_SUPPORT
    TimerSocFlag = 1;
#endif
#ifdef AFE_MODEULE
    AfeTimerCallBack(1);
	// TimerAfeFlag = 1;
#endif

    BatError1Timer += TickCnt;
    BatError2Timer += TickCnt;
    BatError3Timer += TickCnt;

    for(i = 0; i < CELL_NUM; i++)
    {
        DisUnderVolTimer[i] += TickCnt;
    }

    DisOverCurTimer[0] += TickCnt;
    DisOverCurTimer[1] += TickCnt;
    DisOverCurTimer[2] += TickCnt;
    DisOverCurTimer[3] += TickCnt;

    if(BatStatus.Bits.ChgPlugin)
    {
        ChgOverVolTimer[0] += TickCnt;
		ChgOverVolTimer[1] += TickCnt;
        ChgSecTimer += TickCnt;
        ChgOverNtcDispSecTimer += TickCnt;
        ChgOverCurTimer[0] += TickCnt;
        ChgOverCurTimer[1] += TickCnt;
        ChgOverCurTimer[2] += TickCnt;
        ChgSmallCurTimer += TickCnt;
    }

    NtcDisTimer += TickCnt;
    NtcDisReTimer += TickCnt;
    NtcChgTimer += TickCnt;
    NtcChgReTimer += TickCnt;

    if (AteForceCtrlTimer > TickCnt)
    {
    	AteForceCtrlTimer -= TickCnt;
    }
    else
    {
    	AteForceCtrlTimer = 0;
    }

#ifdef UART_DEBUG
    UartDebugCnt += TickCnt;
#endif
}

/******************************************************************************
The main C function.  Program execution starts
here after stack initialization.
******************************************************************************/
int main(void)
{
    HwIntDisable();                                 // 关中断
    HwMcuInit();                                    // 硬件初始化
	Delay1ms(22);									// 系统延时,OZ需要map操作推荐20ms后访问
	SysVarInit();                                   // 系统变量初始化
	DataRecInit();

	KeyInit();
	CalibInit();
#ifdef CAN_AND_PROTOCOL
	AndCanInit();
#endif		
	CanInit();										// CAN2 包间通信初始化
#ifdef SOC_SUPPORT
    SocInit();                                      // SOC初始化
#endif
#ifdef CAN_SW_PROTOCOL
    SwCanInit();
#endif
#ifdef AFE_MODEULE
	AfeInit();
#endif

#ifdef AFECOMPUTERIR
//	BatIRInit();									// 根据项目实际开启	--待调试确认
#endif
//	HwCompInit();									// 根据项目实际开启	--待调试确认
	Dis_Sleep_Cur_V = DIS_SLEEP_CUR_MIN; 

    RGBPwmInit();                                   // RGB灯初始化

    HwIntEnable();                                  // 开中断

	while(1)
    {
    	TaskTickUpdate();

        MiscRun();                              	// 测试模式超时退出
        PowerSafeCheck();

        KeyCheck();                                 // 按键检测
        
        AdcM_Ctrl();								// ADC电压信号检测

        BatCheck();                                 // 电芯检测

        ChgCtrl();                                  // 充电控制

        DisCtrl();                                  // 放电控制
        
        BmsCtrl(); 									// 电池包控制管理

	#ifdef CAN_AND_PROTOCOL
    	AndCanCtrl();								// CAN通讯控制
	#endif

		CanCtrl(); 

#ifdef AFE_MODEULE
		AfeRun();
#endif

        UartBwCtrl();

		PowerCtrl();                          	// 系统电源控制

		LedCtrl();

#ifdef SOC_SUPPORT
        SocCtrl();
#endif
#ifdef CAN_OTA_SL
		OtaSlJudge();
#endif

#ifdef CAN_UPGRADE_BW
		UpgradeBWSchedule();
#endif
	
#ifdef BOOTLOADER
		BootJudge();
#endif
#ifdef UART_DEBUG
//	UartDebug();                                // 调试信息打印	
#endif
    }
}


/*****************************************************************************
 函 数 名  : UartDebug
 功能描述  : 调试信息打印
 输入参数  :
 返 回 值  :
*****************************************************************************/
#ifdef UART_DEBUG
#define UART_SEND_PERIOD        (600/TIMEBASE_LOOP)	// 600ms 调试打印周期
void UartDebug(void)
{


}
#endif
