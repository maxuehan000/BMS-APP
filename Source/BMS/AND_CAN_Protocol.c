
#include "board.h" 


#define BMS_BP_MASTER

#ifdef CAN_AND_PROTOCOL

//#define AND_OTA_FUNC

#define BW_ID_SWITCH					0x00000001UL

#define BW_ID_STD_PC					0x07F1U
#define BW_ID_STD_BMS					0x07F2U

#define SL_CAN_ECU_ID1 					0x1B0		/*参见通讯协议定义*/ 
#define SL_CAN_ECU_ID2 					0x1C0		/*参见通讯协议定义*/ 
#define SL_CAN_ECU_ID3 					0x1E0		/*参见通讯协议定义*/ 

/* V1.1 充电器通讯(0x1A3/0x1B3) */
#define CHG_REQ_CUR_10MA      5000              /* BMS请求最大充电电流 14A, 单位10mA */
static u8 ChgType = 0x00;                      /* 充电器类型 0x00无 0x01普通6A 0x02快充27A 0x03充电机50A 0x5A故障 */
static u16 ChgTypeTimer = 0;                    /* charger comm timeout counter (200ms tick) */

static u8 Ecu_ChgPlugin = 0x5A;		/*有ECU检测到充电器在*/
static u8 Ecu_Sleep = 0x5A;  /*ECU控制休眠*/
static u8 Ecu_LockPower = 0x5A;  /*ECU锁定电源输出*/
/***************define Tx Rx Message Queue****************/
queue AndRxQueue = queue(CanRxMessage, 32);
queue AndTxQueue = queue(CanTxMessage, 16);

#pragma pack(1)						// 按1字节对齐
typedef struct
{
	u8 SA 		: 8;
	u8 DA		: 8;
	u8 PF		: 8;
	u8 DP		: 1;
	u8 Res		: 1;
	u8 Priority	: 3;
	u8 Unused	: 3;
}And_Pdu1_ID;
typedef struct
{
	u8 SA 		: 8;
	u16 PS		: 16;
	u8 DP		: 1;
	u8 Res		: 1;
	u8 Priority	: 3;
	u8 Unused	: 3;
}And_Pdu2_ID;

typedef union
{
	u32 		ExtID;
	And_Pdu1_ID	Pdu1ID;
	And_Pdu2_ID	Pdu2ID;
}And_Can_ID;
#pragma pack()						// 取消1字节对齐

typedef enum
{
//	ID_NULL = 0x00,

	ID_DSP1 = 0x28,
	ID_DSP2 = 0x29,
	ID_BMS_SL = 0xF4,
	ID_MCU1 = 0xEF,
	ID_MCU2 = 0xF0,
	ID_SW = 0x05,
	ID_TD = 0xF9,
	ID_CHG = 0x56, //充电器
	ID_IOT = 0x18,
	ID_SHIFTER = 0x20,
	ID_SHIFTER_KEY = 0x21,
	ID_BC = 0xFF, //广播
}ID_NODE;

#ifdef BMS_BP_MASTER
#define ID_BMS_NODE		ID_BMS_SL
#endif

#define PF_MAX_FOR_PDU1				239
#define PRIORITY_INFO_DEFAULT		6
#define BMS_CAN_BC_OUT_TIME			(3000/TIMEBASE_LOOP)	// 3S, BMS stop broadcase




#define CAN_TIME_OUT_DELAY			(3000)					// 4500*1mS = 4.5s

typedef enum
{
	STD_BMS_INFO1 = 0x1B01,
	STD_BMS_INFO2 = 0x1B02,
	STD_BMS_INFO3 = 0x1B03,
    STD_BMS_INFO4 = 0x1B04,

	STD_BMS_ACK01 = 0x1E01,
	STD_BMS_ACK02 = 0x1E02,
	STD_BMS_ACK03 = 0x1E03,
	STD_BMS_ACK04 = 0x1E04,
	STD_BMS_ACK05 = 0x1E05,
	STD_BMS_ACK06 = 0x1E06,
	STD_BMS_ACK07 = 0x1E07,
	STD_BMS_ACK08 = 0x1E08,
	STD_BMS_ACK09 = 0x1E09,
	STD_BMS_ACK10 = 0x1E0A,
	STD_BMS_ACK11 = 0x1E0B,
	STD_BMS_ACK12 = 0x1E0C,
	STD_BMS_ACK13 = 0x1E0D,
}BMS_STD_E;

void SL_CanBmsMsgTransmit(BMS_STD_E index);

static u16 CanToTimer = 0;
//static u16 BmsLogIndex = 0;

typedef enum
{
	//BMS->其他
	PGN_BMS_INFO1 = 0x01FF,                 //电池包信息(100ms广播）
	PGN_BMS_INFO2 = 0x02FF, 	        	//电池包信息(100ms广播）

	PGN_BMS_FW_INFO = 0x5000,         		//固件信息
	PGN_BMS_CAP_INFO = 0x5100,         		//容量信息
	PGN_BMS_STATE_INFO = 0x5200,			//状态信息

}BMS_PGN_E;




static CanRxMessage AndCanRxMsgNow;
static CanRxMessage SlCanRxMsgNow;

typedef struct
{
	u32 Pgn;
	u8  TotalPack;
	u8  CurrentPackIndex;
	u16 PackBytes;
	u32 PackNum;
}CAN_Multi_Data;

typedef struct
{
	volatile u8 TxPeriodTimer[6];
	u16 BroadCaseTimer;
	u16 HeartBeatTimer;
	u16 DetInWaitTimer;			/* 唤醒后在位检测等待计时(10ms节拍) */
	u8  WarnCode;
	u8  ProtCode;
	u8  ErroCode;
	u8  RxFlag;
	u16 RxOutTimer;
	CAN_Multi_Data  MultiData;
	CAN_Multi_Data  OtaMultiData;
}And_CAN_Info;
And_CAN_Info AndCanInfo = {0};

/**************************hal layer**********************/
#define AND_CAN_DEV				CAN1
/* CAN波特率参数配置 */
#define  CAN_BAUDRATE_1M            1
#define  CAN_BAUDRATE_500K          2
#define  CAN_BAUDRATE_250K          3
#define  CAN_BAUDRATE_125K          4
#define  CAN_BAUDRATE               CAN_BAUDRATE_500K     //波特率1000K

#if(CAN_BAUDRATE==CAN_BAUDRATE_1M)
#define   CAN_BIT_RSJW              CAN_RSJW_1tq
#define   CAN_BIT_BS1               CAN_TBS1_13tq
#define   CAN_BIT_BS2               CAN_TBS2_4tq
#define   CAN_BAUDRATEPRESCALER     2
#elif(CAN_BAUDRATE==CAN_BAUDRATE_500K)
#define   CAN_BIT_RSJW              CAN_RSJW_1tq
#define   CAN_BIT_BS1               CAN_TBS1_14tq
#define   CAN_BIT_BS2               CAN_TBS2_3tq
#define   CAN_BAUDRATEPRESCALER     4
#elif(CAN_BAUDRATE==CAN_BAUDRATE_250K)
#define   CAN_BIT_RSJW              CAN_RSJW_1tq
#define   CAN_BIT_BS1               CAN_TBS1_13tq
#define   CAN_BIT_BS2               CAN_TBS2_2tq
#define   CAN_BAUDRATEPRESCALER     4
#elif(CAN_BAUDRATE==CAN_BAUDRATE_125K)
#define   CAN_BIT_RSJW              CAN_RSJW_1tq
#define   CAN_BIT_BS1               CAN_TBS1_10tq
#define   CAN_BIT_BS2               CAN_TBS2_5tq
#define   CAN_BAUDRATEPRESCALER     8
#endif
void CAN_Filter_Init(void)
{
    CAN_FilterInitType CAN_FilterInitStructure;

    /* CAN1 挂多个协议(星海图+松灵OTA+蓝微产测+蓝微升级)，统一不过滤，由软件按ID分发 */
    CAN_FilterInitStructure.Filter_Num            = 0;
    CAN_FilterInitStructure.Filter_Mode           = CAN_Filter_IdMaskMode;
    CAN_FilterInitStructure.Filter_Scale          = CAN_Filter_32bitScale;
    CAN_FilterInitStructure.Filter_HighId         = 0;
    CAN_FilterInitStructure.Filter_LowId          = 0;
    CAN_FilterInitStructure.FilterMask_HighId     = 0;
    CAN_FilterInitStructure.FilterMask_LowId      = 0;
    CAN_FilterInitStructure.Filter_FIFOAssignment = CAN_FIFO0;
    CAN_FilterInitStructure.Filter_Act            = ENABLE;
    CAN1_InitFilter(&CAN_FilterInitStructure);

    /* IT Configuration for CAN */
    CAN_INTConfig(AND_CAN_DEV, CAN_INT_FMP0, ENABLE);
    CAN_INTConfig(AND_CAN_DEV, CAN_INT_FMP1, ENABLE);
}

/**
 * @brief  CAN Interrupt Configures .
 */
void CAN_NVIC_Config(void)
{
//    NVIC_InitType NVIC_InitStructure;
//    NVIC_InitStructure.NVIC_IRQChannel                   = CAN_RX0_IRQn;
//    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;
//    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 0x0;
//    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE;
//    NVIC_Init(&NVIC_InitStructure);

//    NVIC_InitStructure.NVIC_IRQChannel                   = CAN_RX1_IRQn;
//    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;
//    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 0x0;
//    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE;
//    NVIC_Init(&NVIC_InitStructure);
}

void CAN_RX0_IRQHandler_CallBack(void)
{
	CanRxMessage RxMsg;

	CAN_ReceiveMessage(AND_CAN_DEV, CAN_FIFO0, &RxMsg);
	queue_push_back(AndRxQueue, &RxMsg);
}
void CAN_RX1_IRQHandler_CallBack(void)
{
	CanRxMessage RxMsg;

	CAN_ReceiveMessage(AND_CAN_DEV, CAN_FIFO1, &RxMsg);
	queue_push_back(AndRxQueue, &RxMsg);
}

void AndHwCanInit(void)
{
    CAN_InitType CAN_InitStructure;

    /* Struct init*/
    CAN_InitStruct(&CAN_InitStructure);

    /* CAN register deinit (时钟已由 McuHal 开启) */
    CAN_DeInit(AND_CAN_DEV);

    /* CAN cell init */
    CAN_InitStructure.TTCM              = DISABLE;
    CAN_InitStructure.ABOM              = ENABLE;
    CAN_InitStructure.AWKUM             = DISABLE;
    CAN_InitStructure.NART              = DISABLE;
    CAN_InitStructure.RFLM              = DISABLE;
    CAN_InitStructure.TXFP              = ENABLE;
    CAN_InitStructure.OperatingMode     = CAN_Normal_Mode;
    CAN_InitStructure.RSJW              = CAN_BIT_RSJW;
    CAN_InitStructure.TBS1              = CAN_BIT_BS1;
    CAN_InitStructure.TBS2              = CAN_BIT_BS2;
    CAN_InitStructure.BaudRatePrescaler = CAN_BAUDRATEPRESCALER;
    /*Initializes the CAN */
    CAN_Init(AND_CAN_DEV, &CAN_InitStructure);

    CAN_Filter_Init();
}
static u8 TimerAndCanFlag;
void AndCanTimerCallBack(u8 ticks)
{
	static u8 Div10ms = 0;

	TimerAndCanFlag = 1;

	Div10ms += ticks;
	if (Div10ms < 10)
		return;
	Div10ms -= 10;

	AndCanInfo.TxPeriodTimer[0]++;
	AndCanInfo.TxPeriodTimer[1]++;
	AndCanInfo.TxPeriodTimer[2]++;
	AndCanInfo.TxPeriodTimer[3]++;
	AndCanInfo.TxPeriodTimer[4]++;
	AndCanInfo.TxPeriodTimer[5]++;
	if (AndCanInfo.BroadCaseTimer)
	{
		AndCanInfo.BroadCaseTimer--;
	}
	if (AndCanInfo.HeartBeatTimer)
	{
		AndCanInfo.HeartBeatTimer--;
	}
	if (AndCanInfo.DetInWaitTimer)
	{
		AndCanInfo.DetInWaitTimer--;
		SleepOrPowerOffPause();		/* 在位检测(3s)期间持续暂停休眠/关机, 保证唤醒后5s内不进入休眠 */
	}
}


void SL_CanBmsMsgTransmit(BMS_STD_E index)
{
	u8 i = 0;
	u8  MyId = 0;
	u8  data8 = 0;
	u16 data16 = 0;
	u32 data32 = 0;
	static u32 frame_index = 0;
	CanTxMessage TxMsg = {0};
	
	MyId = MultiCanAddr();	
//	TxMsg.StdId  = SL_CAN_ECU_ID1 + MyId;			// 11位标准ID (根据并包分配ID获取)
	TxMsg.IDE   = CAN_ID_STD;           			// 标准帧标识符
	TxMsg.RTR   = CAN_RTRQ_DATA;					// 数据帧
	TxMsg.DLC   = 8;                    			// 发送8字节数据
	
	switch (index)
	{
		case STD_BMS_INFO1:
			TxMsg.StdId  = SL_CAN_ECU_ID1 + MyId;	// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x01;					// 第一包数据
			TxMsg.Data[1] = BmsGetSystemState();	// 电池工作状态
			TxMsg.Data[2] = BmsGetWarnState();		// 电池保护信息
			
			data16 = BatData.VolTotal/10;			// 电池总电压,单位为10mV
			TxMsg.Data[3] = (u8)data16;
			TxMsg.Data[4] = (u8)(data16 >> 8);
			
			data16 = (u16)(AfeGetCurrentFilt()/10);	// 电池总电流,单位为10mA
			TxMsg.Data[5] = (u8)data16;
			TxMsg.Data[6] = (u8)(data16 >> 8);
			TxMsg.Data[7] = (u8)SocInfo.SocS;
			break;
			
		case STD_BMS_INFO2:
			TxMsg.StdId  = SL_CAN_ECU_ID1 + MyId;	// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x02;					// 第二包数据
			data16 = BatData.VolMax;
			TxMsg.Data[1] = (u8)data16;
			TxMsg.Data[2] = (u8)(data16 >> 8);
			
			data16 = BatData.VolMin;
			TxMsg.Data[3] = (u8)data16;
			TxMsg.Data[4] = (u8)(data16 >> 8);
			
			data16 = BatNtcTempMax;
			TxMsg.Data[5] = (u8)data16;
			TxMsg.Data[6] = (u8)(data16 >> 8);
			
			data8 = 0;
			
			if(BatStatus.Bits.PDmos)				// predischarge now driven by PB1 (PRE_DIS_ON), not AFE PDSG
			{
				data8 +=1;
			}
			if(BatStatus.Bits.Dmos && AfeStatus.Bits.DSG_EN)
			{
				data8 +=2;
			}
			if(BatStatus.Bits.Cmos && AfeStatus.Bits.CHG_EN)
			{
				data8 +=4;
			}
			TxMsg.Data[7] = data8;
			break;
	
		case STD_BMS_INFO3:
			TxMsg.StdId  = SL_CAN_ECU_ID1 + MyId;	// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x03;					// 第三包数据
			data16 = BatNtcTempMin;
			TxMsg.Data[1] = (u8)data16;
			TxMsg.Data[2] = (u8)(data16 >> 8);
			
			data16 = MosNtcTemp[0];
			TxMsg.Data[3] = (u8)data16;
			TxMsg.Data[4] = (u8)(data16 >> 8);
			
			data16 = MosNtcTemp[1];
			TxMsg.Data[5] = (u8)data16;
			TxMsg.Data[6] = (u8)(data16 >> 8);
			
			TxMsg.Data[7] = GetDetId(); //电池包插槽ID
			break;
		case STD_BMS_INFO4:
            TxMsg.StdId  = SL_CAN_ECU_ID1 + MyId;	// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x04;					// 第四包数据
        
            /* 电池保护状态1 */
            data8 = 0;
            if(BatStatus.Bits.ChgOV || BatStatus.Bits.ChgFC)
                data8 |= 0x01;
            if(BatStatus.Bits.DisUV)
                data8 |= 0x02;
            if(BatStatus.Bits.BatErr)
                data8 |= 0x04;
            if(BatStatus.Bits.DisOC)
                data8 |= 0x08;
            if(BatStatus.Bits.ChgOC)
                data8 |= 0x10;
            if(BatStatus.Bits.DisSC)
                data8 |= 0x20;
            if(BatStatus.Bits.DisOT)
                data8 |= 0x40;
            if(BatStatus.Bits.ChgOT && BatStatus.Bits.ChgPlugin)
                data8 |= 0x80;
            TxMsg.Data[1] = data8;
            
            /* 电池保护状态2 */
            data8 = 0;
            if(BatStatus.Bits.ChgMOT && BatStatus.Bits.ChgPlugin)
                data8 |= 0x01;
            if(BatStatus.Bits.DisMOT)
                data8 |= 0x02;
            if(BatStatus.Bits.AfeErr)
                data8 |= 0x04;
            if(BatStatus.Bits.CanErr)
                data8 |= 0x08;
           //	if(BatStatus.Bits.xxx)  //RTC通讯故障
           //       data8 |= 0x10;
           //	if(BatStatus.Bits.xxx)  //外部flash故障
           //       data8 |= 0x20;
            if(BatStatus.Bits.CellNtcErr)
                data8 |= 0x40;
            if(BatStatus.Bits.DNtcErr || BatStatus.Bits.CNtcErr)
                data8 |= 0x80;
            TxMsg.Data[2] = data8;
            
            /* 电池保护状态3 */
            data8 = 0;
//            if(BatStatus.Bits.FuseBlow)
//                data8 |= 0x01;
            if(BatStatus.Bits.ChgER)
                data8 |= 0x02;
           //	if(BatStatus.Bits.xxx)  //并包故障
           //       data8 |= 0x04;
            if(BatStatus.Bits.CMosErr)
                data8 |= 0x08;
            if(BatStatus.Bits.DMosErr)
                data8 |= 0x10;
            TxMsg.Data[3] = data8;
						
						TxMsg.Data[4] = frame_index&0xFF;
						TxMsg.Data[5] = (frame_index>>8)&0xFF;
						TxMsg.Data[6] = (frame_index>>16)&0xFF;
						TxMsg.Data[7] = (frame_index>>24)&0xFF;
            TxMsg.DLC   = 8;
						
						if(frame_index == 0xFFFFFFFF)
						{
							frame_index = 0;
						}else
						{
							frame_index++;
						}
            break;
		case STD_BMS_ACK01:							// 指定BMS发关机指令
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;	// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x01;
			TxMsg.Data[1] = 0x5A;
			TxMsg.Data[2] = 0xA5;
			TxMsg.DLC   = 3;						// 发送3字节数据
			break;	
			
		case STD_BMS_ACK02:							// 指定BMS发复位指令
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;	// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x02;
			TxMsg.Data[1] = 0x4B;
			TxMsg.Data[2] = 0xB4;
			TxMsg.DLC   = 3;						// 发送3字节数据
			break;
			
		case STD_BMS_ACK03:							// 指定BMS发查询版本命令
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;	// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x03;
			
			TxMsg.Data[1] = *((u8*)SW_VERSION + 11);	// 软件版本
			TxMsg.Data[2] = *((u8*)SW_VERSION + 12);	// 软件版本
			
			TxMsg.Data[3] = '0';//DataFlashAtOnceSave.HwCode[0]; //*((u8*)HW_VERSION + 10);	// 硬件版本
			TxMsg.Data[4] = 'A';//DataFlashAtOnceSave.HwCode[1]; //*((u8*)HW_VERSION + 11);	// 硬件版本
			TxMsg.DLC   = 5;							// 发送5字节数据
			break;
			
		case STD_BMS_ACK04:								// 查询各节电芯电压
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;		// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x04;
			for (i=0; i<CELL_NUM*2/6; i++)
    		{        		
    			TxMsg.Data[1] = i+1;
				TxMsg.Data[2] = (u8)BatData.Bat[i*3+0].Vol; 
                TxMsg.Data[3] = (u8)(BatData.Bat[i*3+0].Vol >> 8);     
                TxMsg.Data[4] = (u8)BatData.Bat[i*3+1].Vol;
                TxMsg.Data[5] = (u8)(BatData.Bat[i*3+1].Vol >> 8);     
                TxMsg.Data[6] = (u8)BatData.Bat[i*3+2].Vol;
                TxMsg.Data[7] = (u8)(BatData.Bat[i*3+2].Vol >> 8);      
				TxMsg.DLC = 8;   
				queue_push_back(AndTxQueue, &TxMsg);
			}
            TxMsg.Data[1] = i+1;
			TxMsg.Data[2] = (u8)BatData.Bat[12].Vol;   // 第13节电芯(索引12)
            TxMsg.Data[3] = (u8)(BatData.Bat[12].Vol >> 8);
            TxMsg.Data[4] = 0;
            TxMsg.Data[5] = 0;
            TxMsg.Data[6] = 0;
            TxMsg.Data[7] = 0;
			TxMsg.DLC = 8;   
			break;	
			
		case STD_BMS_ACK05:								// 查询各电芯温度&Mos温度
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;		// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x05;
			TxMsg.Data[1] = 0x01;
			TxMsg.Data[2] = (u8)BatNtcTemp[0];
            TxMsg.Data[3] = (u8)(BatNtcTemp[0] >> 8);
            TxMsg.Data[4] = (u8)BatNtcTemp[1];
            TxMsg.Data[5] = (u8)(BatNtcTemp[1] >> 8);
			TxMsg.Data[6] = (u8)BatNtcTemp[2];
            TxMsg.Data[7] = (u8)(BatNtcTemp[2] >> 8);
            TxMsg.DLC = 8;   
			queue_push_back(AndTxQueue, &TxMsg);
			
            TxMsg.Data[1] = 0x02;
			TxMsg.Data[2] = (u8)MosNtcTemp[0];
            TxMsg.Data[3] = (u8)(MosNtcTemp[0] >> 8);
            TxMsg.Data[4] = (u8)MosNtcTemp[1];
            TxMsg.Data[5] = (u8)(MosNtcTemp[1] >> 8);
            TxMsg.DLC = 6;  
			break;
			
		case STD_BMS_ACK06:								// 查询总上电的次数&休眠次数
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;		// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x06;
			data32 = DataFlashPowerDownSave.Soc.Rmc;	//DataFlashPowerDownSave.PowerOnCnt;	// 上电次数
			TxMsg.Data[1] = (u8)data32;
			TxMsg.Data[2] = (u8)(data32 >> 8);
            TxMsg.Data[3] = (u8)(data32 >> 16);
            
			data32 = DataFlashPowerDownSave.Soc.Fcc;	//DataFlashPowerDownSave.WakeUpCnt;	// 休眠次数
            TxMsg.Data[4] = (u8)data32;
            TxMsg.Data[5] = (u8)(data32 >> 8);
            TxMsg.Data[6] = (u8)(data32 >> 16);
            TxMsg.Data[7] = 0;
            TxMsg.DLC = 8;
			break;
		case STD_BMS_ACK07:								// 查询SOH&循环次数
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;		// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x07;

			TxMsg.Data[1] = DataFlashPowerDownSave.Soc.Soh;	// SOH
			data16 = DataFlashPowerDownSave.Soc.Cycle;	// 循环次数
		  TxMsg.Data[2] = (u8)data16;
			TxMsg.Data[3] = (u8)(data16 >> 8);         
		
		  data16 = DataFlashPowerDownSave.Soc.RmcDisp;	// 剩余容量
		  TxMsg.Data[4] = (u8)data16;
			TxMsg.Data[5] = (u8)(data16 >> 8);      
		
            TxMsg.DLC = 6;
			break;		
		case STD_BMS_ACK08:								// 查询二维码 --> 多包发送
		{	
			u8 i;
        	u16 len;
        	
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;		// 11位标准ID:0x1B0 (根据并包分配ID获取)
			
			len = 6;
			TxMsg.DLC = 8;
        	for (i=0; i<len; i++)
        	{
        		TxMsg.Data[0] = 0x08;					// 
        		TxMsg.Data[1] = i+1;					// index
				if(i == 5)
				{
					memcpy(&TxMsg.Data[2], DataFlashAtOnceSave.QRCode+(i*6), 2);
					TxMsg.Data[4] = 0;
					TxMsg.Data[5] = 0;
					TxMsg.Data[6] = 0;
					TxMsg.Data[7] = 0;
				}
				else
				{
					memcpy(&TxMsg.Data[2], DataFlashAtOnceSave.QRCode+(i*6), 6);
				}
        		queue_push_back(AndTxQueue, &TxMsg);
        	}
        	
        }
		return;											// 设置硬件版本
    case STD_BMS_ACK09:		
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;		// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x09;

			AtOnceSaveDataRead();
			TxMsg.Data[1] = '0';						//DataFlashAtOnceSave.HwCode[0];	
			TxMsg.Data[2] = 'A';							//DataFlashAtOnceSave.HwCode[1];
      		TxMsg.DLC = 3;			
			break;
			
		case STD_BMS_ACK10:								// 查询Log记录 --> 多包发送
		{	
//			u8 i;
//        	u16 len;
//        	//u8 Log[sizeof(BMS_DATA_LOG)] = {0};
//        	
//        	//BmsLogRead(BmsLogIndex, Log);				// 读取当前日志序号对应的log信息
//			
//					u8 Log[sizeof(BMS_LOG)];
//					EfLogRead(BmsLogIndex, Log);		// 读取当前日志序号对应的log信息
//        	
//			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;		// 11位标准ID:0x1B0 (根据并包分配ID获取)
//			TxMsg.Data[0] = 0x0A;						// 查询Log记录
//			TxMsg.Data[1] = 0x01;						// 第一帧数据
//			data16 = BmsLogIndex;						// 日志序号,低字节在前,从0开始,0表示最新的一条记录。
//			TxMsg.Data[2] = (u8)data16;	
//			TxMsg.Data[3] = (u8)(data16 >> 8);
//			data16 = sizeof(BMS_LOG); //sizeof(BMS_DATA_LOG);				// 标识后面有效数据个数
//			TxMsg.Data[4] = (u8)data16;
//			TxMsg.Data[5] = (u8)(data16 >> 8);
//			TxMsg.DLC = 6;
//            queue_push_back(AndTxQueue, &TxMsg);
//			
//			len = (sizeof(BMS_LOG)+5)/6; //(sizeof(BMS_DATA_LOG)+5)/6;
//			TxMsg.DLC = 8;
//        	for (i=0; i<len; i++)
//        	{
//        		TxMsg.Data[0] = 0x0A;					// 查询Log记录
//        		TxMsg.Data[1] = i+2;					// index
//        		memcpy(&TxMsg.Data[2], Log+(i*6), 6);
//        		queue_push_back(AndTxQueue, &TxMsg);
//        	}
        	
        }
		return;											// 多包发送,直接退出
		
		case STD_BMS_ACK11:								// 指定BMS发关机指令
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;		// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x0B;
			TxMsg.Data[1] = 0xB1;
			TxMsg.Data[2] = 0xB2;
			TxMsg.DLC   = 3;							// 发送3字节数据
			break;	
			
		case STD_BMS_ACK12:								// 指定BMS发RTC校准命令
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;		// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x0C;
		
		  TxMsg.Data[1] = AndCanRxMsgNow.Data[1];
			TxMsg.Data[2] = AndCanRxMsgNow.Data[2];
			TxMsg.Data[3] = AndCanRxMsgNow.Data[3];
			TxMsg.Data[4] = AndCanRxMsgNow.Data[4];
			TxMsg.Data[5] = AndCanRxMsgNow.Data[5];
			TxMsg.Data[6] = AndCanRxMsgNow.Data[6];
			TxMsg.Data[7] = AndCanRxMsgNow.Data[7];
		
			TxMsg.DLC   = 8;							// 发送8字节数据
			break;
		
		case STD_BMS_ACK13:								// 指定BMS发查询版本命令
			TxMsg.StdId  = SL_CAN_ECU_ID3 + MyId;		// 11位标准ID:0x1B0 (根据并包分配ID获取)
			TxMsg.Data[0] = 0x0D;
			
			TxMsg.Data[1] = 'B'; //电池包型号BW14S4P
		  	TxMsg.Data[2] = 'W';
		  	TxMsg.Data[3] = '1';
			TxMsg.Data[4] = '3';
		  	TxMsg.Data[5] = 'S';
		  	TxMsg.Data[6] = '3';
		  	TxMsg.Data[7] = 'P';
		
		  	TxMsg.DLC   = 8;							// 发送8字节数据
			break;
		default:
			return;
	}
	
	queue_push_back(AndTxQueue, &TxMsg);
}


/* V1.1 充电器应答发送(0x1B3) */
void SL_CanChgMsgTransmit(void)
{
	u16 data16 = 0;
	CanTxMessage TxMsg = {0};

	TxMsg.IDE   = CAN_ID_STD;
	TxMsg.RTR   = CAN_RTRQ_DATA;
	TxMsg.StdId = 0x1B3;			// V1.1 充电器应答ID
	TxMsg.DLC   = 8;

	TxMsg.Data[0] = 0x01;			// CMD指令码

	/* 允许充电标识: 0禁止 1允许 */
	TxMsg.Data[1] = BatStatus.Bits.ChgAble ? 1 : 0;

	/* 充满标识: 0未充满 1充满 */
	TxMsg.Data[2] = (BatStatus.Bits.ChgOV || BatStatus.Bits.ChgFC) ? 1 : 0;

	/* 请求电压: 满充总压, 单位10mV */
	data16 = (u16)(CHG_OVER_VOL_TOTAL / 10);
	TxMsg.Data[3] = (u8)data16;
	TxMsg.Data[4] = (u8)(data16 >> 8);

	/* 请求电流: 按充电器类型, 单位10mA, 受BMS最大充电电流限制 */
	switch(ChgType)
	{
		case 0x01:	data16 = 600;	break;	// 普通充电器 6A
		case 0x02:	data16 = 2700;	break;	// 快充充电器 27A
		case 0x03:	data16 = 5000;	break;	// 充电机 50A(默认30A)
		default:	data16 = 0;		break;
	}
	if(data16 > CHG_REQ_CUR_10MA)
	{
		data16 = CHG_REQ_CUR_10MA;
	}
	TxMsg.Data[5] = (u8)data16;
	TxMsg.Data[6] = (u8)(data16 >> 8);

	/* Rcv: 预留, 仅充电机交互时使用(电流分段), 普通场景为0 */
	TxMsg.Data[7] = 0;

	queue_push_back(AndTxQueue, &TxMsg);
}


#if 0	// 屏蔽 CAN1 CAN2 状态上报帧(0x3B0+addr)
/* V1.3 CAN1标准帧: 上报本包CAN2(并包)通信状态, ID=0x3B0+addr */
void SL_CanMtStateMsgTransmit(void)
{
	u8 MyId = 0;
	CanTxMessage TxMsg = {0};

	MyId = MultiCanAddr();
	TxMsg.IDE   = CAN_ID_STD;
	TxMsg.RTR   = CAN_RTRQ_DATA;
	TxMsg.StdId = 0x3B0 + MyId;			// CAN2并包通信状态上报帧
	TxMsg.DLC   = 8;

	TxMsg.Data[0] = ReadMtOkMark();			// CAN2握手: 0未广播/0x5A已广播/0x5B已收到对端两次数据=通信上
	TxMsg.Data[1] = BatStatus.Bits.CanErr;		// CAN2通信异常标志(1=异常)
	TxMsg.Data[2] = ReadOtherBatMsgSeen();		// 是否收到过对端报文(0x5A=收到过对端包)
	TxMsg.Data[3] = ReadSingleBatFlag();		// 单包模式(1=未识别到并包对端)
	TxMsg.Data[4] = MyId;						// 本包并包地址
	TxMsg.Data[5] = ReadAddrConflict();		// 地址冲突标志
	TxMsg.Data[6] = (ReadIsMaxBatFlag()<<1) | ReadIsMinBatFlag();	// 身份: bit1高压 bit0低压
	TxMsg.Data[7] = ChgOpenSrc;				// 最后开充电MOS触发源(0无)

	queue_push_back(AndTxQueue, &TxMsg);
}

#endif

#if 0	// 屏蔽 CAN1 诊断测试帧(0x7A0/0x7C0)
/* 诊断: CAN2并包通信状态测试帧, ID=0x7A0+addr */
void SL_CanMzStateDiagTransmit(void)
{
	u8 MyId = 0;
	CanTxMessage TxMsg = {0};

	MyId = MultiCanAddr();
	TxMsg.IDE   = CAN_ID_STD;
	TxMsg.RTR   = CAN_RTRQ_DATA;
	TxMsg.StdId = 0x7A0 + MyId;			// CAN2诊断帧
	TxMsg.DLC   = 8;

	TxMsg.Data[0] = ReadMtOkMark();				// CAN2握手: 0/0x5A已广播/0x5B成功
	TxMsg.Data[1] = ReadNoMainComMark();			// 主板通讯超时计数(>=0x5A触发CanErr)
	TxMsg.Data[2] = (u8)ReadNoMainTimer();			// NoMainTimer低8位
	TxMsg.Data[3] = (u8)(ReadNoMainTimer()>>8);		// NoMainTimer高8位
	TxMsg.Data[4] = BatStatus.Bits.CanErr;			// CAN2通信异常标志
	TxMsg.Data[5] = ReadOtherBatMsgSeen();			// 是否收到对端报文(0x5A=收到)
	TxMsg.Data[6] = MyId;							// 本包并包地址
	TxMsg.Data[7] = (BatStatus.Bits.DetIn) | (BatStatus.Bits.ChgPlugin<<1)
	              | (BatStatus.Bits.KeyOn<<2) | (BatStatus.Bits.Active<<3)
	              | (ReadSingleBatFlag()<<4) | (ReadAddrConflict()<<5);	// 在位/充电器/开机/激活/单包/冲突

	queue_push_back(AndTxQueue, &TxMsg);

	/* 第二帧: CAN2 错误状态诊断帧, ID=0x7C0+addr, 用于确认是否进入 BusOff/错误计数累积 */
	TxMsg.StdId = 0x7C0 + MyId;
	TxMsg.DLC   = 8;
	TxMsg.Data[0] = (u8)CAN_GetLSBTransmitErrCounter(CAN2);	// TEC 发送错误计数(低8位)
	TxMsg.Data[1] = (u8)CAN_GetReceiveErrCounter(CAN2);			// REC 接收错误计数
	TxMsg.Data[2] = (u8)CAN_GetLastErrCode(CAN2);				// LEC 最后错误码
	TxMsg.Data[3] = ((CAN_GetFlagSTS(CAN2, CAN_FLAG_BOFFL)==SET) ? 0x04 : 0x00)
	               | ((CAN_GetFlagSTS(CAN2, CAN_FLAG_EPVFL)==SET) ? 0x02 : 0x00)
	               | ((CAN_GetFlagSTS(CAN2, CAN_FLAG_EWGFL)==SET) ? 0x01 : 0x00);	// bit2=BusOff bit1=ErrorPassive bit0=ErrorWarning
	TxMsg.Data[4] = MyId;								// 本包地址
	TxMsg.Data[5] = ReadMtOkMark();						// 握手状态(对照)
	TxMsg.Data[6] = 0;
	TxMsg.Data[7] = 0;
	queue_push_back(AndTxQueue, &TxMsg);
}

#endif

void SlCanBmsReceiveProcess(void)
{
	u8 cmd = 0;
	u8 MyId1 = 0;
	u8 MyId2 = 0;
	
	/* 任意收到的报文都视为总线有数据: 刷新通讯超时并按按键方式上电激活 */
	BatStatus.Bits.CanTO = 0;
	CanToTimer = 0;
	BatStatus.Bits.PowerOff = 0;		// 退出关机
	BatStatus.Bits.KeyOn   = 1;		// 上电激活
	BatStatus.Bits.Active  = 1;		// 激活标识(与按键一致)
	BatStatus.Bits.Sleep   = 0;		// 退出休眠
	SleepOrPowerOffPause();			// 暂停休眠/关机倒计时
	AndCanInfo.DetInWaitTimer = 500;	// 唤醒后等待在位检测5s(500*10ms)
	/* CAN2 重连判定: CAN1 收到对端包(0x1B0段, addr不同)的标准帧 → 通知重连策略 */
	MyId1 = MultiCanAddr() & 0x0F;
	MyId2 = (u8)SlCanRxMsgNow.StdId & 0x0F;
	if ((SlCanRxMsgNow.StdId >= SL_CAN_ECU_ID1) && (SlCanRxMsgNow.StdId < (SL_CAN_ECU_ID1 + 0x10))
		&& (MyId1 != 0) && (MyId2 != 0) && (MyId1 != MyId2))
	{
		MtReconnectNotifyPeerSeenOnCan1();
	}

	
	if(SlCanRxMsgNow.StdId == 0x1c3)
	{
		
		BatStatus.Bits.CanTO = 0;
    	CanToTimer = 0;
		
		if(AndCanRxMsgNow.Data[0] == 1)
		{
			if((AndCanRxMsgNow.Data[1] == 0x5A) && (AndCanRxMsgNow.Data[2] == 0xA5))
			{
				BatStatus.Bits.PowerOff = 1;
				BatStatus.Bits.ShutDown = 1;
				ShutDownTimer = 100;			// 延迟100*10ms = 1s关机下电
				BatStatus.Bits.KeyOn = 0;
			}
		}
		
		if(AndCanRxMsgNow.Data[0] == 2)
		{
			if((AndCanRxMsgNow.Data[1] == 0x4B) && (AndCanRxMsgNow.Data[2] == 0xB4))
			{
				BatStatus.Bytes.DisProt = 0;
			    BatStatus.Bytes.ChgProt = 0;
			    BatStatus.Bytes.HardFault = 0;
			//	BatStatus.Bytes.InputState = 0;
			//	BatStatus.Bytes.BmsState = 0;
				  SetDisResetState();
			}
		}
		
		if(AndCanRxMsgNow.Data[0] == 4)
		{
			if(AndCanRxMsgNow.Data[1] == 0x1) //主板进入休眠
			{
				SetSingleMosOnState();
				Ecu_Sleep = 1;
			}else if(AndCanRxMsgNow.Data[1] == 0x0) //主板退出休眠
			{
				ClearSingleMosOnState();
				Ecu_Sleep = 0;
			}
		}
		
		if(AndCanRxMsgNow.Data[0] == 5)
		{
			if((AndCanRxMsgNow.Data[1] == 0x5A) && (AndCanRxMsgNow.Data[2] == 0xB4))
			{
				//锁定输出
				Ecu_LockPower = 1;
			}
		}
	}
	
	if(SlCanRxMsgNow.StdId == 0x1A3)	// V1.1 充电器广播
	{
		BatStatus.Bits.CanTO = 0;
		CanToTimer = 0;
		
		if(AndCanRxMsgNow.Data[0] == 0x01)	// CMD指令码
		{
			ChgType = AndCanRxMsgNow.Data[1];	// 充电器类型
			ChgTypeTimer = 10;                     // refresh timeout: 10*200ms = 2s
			
			if((ChgType != 0x00) && (ChgType != 0x5A))	// 充电器接入且非故障
			{
				BatStatus.Bits.KeyOn = 1;		// 上电激活
			}
		}
	}
	
	if(SlCanRxMsgNow.StdId == 0x1d1 || SlCanRxMsgNow.StdId == 0x1d2)
	{
//		BatStatus.Bits.KeyOn = 1;					// -->强制设置上电激活标识
		BatStatus.Bits.CanTO = 0;
    	CanToTimer = 0;
    	
    	MyId1 = MultiCanAddr() & 0x0F;
    	MyId2 = (u8)SlCanRxMsgNow.StdId & 0x0F;
    	if(MyId1 != MyId2)							// 并包，区分ID
    	{
			return;
    	}
		
		cmd = AndCanRxMsgNow.Data[0];
		
		switch(cmd)
		{
			case 1:
				if((AndCanRxMsgNow.Data[1] == 0x5A) && (AndCanRxMsgNow.Data[2] == 0xA5))
				{
					BatStatus.Bits.PowerOff = 1;
					BatStatus.Bits.ShutDown = 1;
					ShutDownTimer = 100;			// 延迟100*10ms = 1s关机下电
					BatStatus.Bits.KeyOn = 0;
					SL_CanBmsMsgTransmit(STD_BMS_ACK01);
				}
				break;
		
			case 2:
				if((AndCanRxMsgNow.Data[1] == 0x4B) && (AndCanRxMsgNow.Data[2] == 0xB4))
				{
					BatStatus.Bytes.DisProt = 0;
				    BatStatus.Bytes.ChgProt = 0;
				    BatStatus.Bytes.HardFault = 0;
				//	BatStatus.Bytes.InputState = 0;
				//	BatStatus.Bytes.BmsState = 0;
					SL_CanBmsMsgTransmit(STD_BMS_ACK02);
				}
				break;
				
			case 3:
				SL_CanBmsMsgTransmit(STD_BMS_ACK03);
				break;
				
			case 4:
				SL_CanBmsMsgTransmit(STD_BMS_ACK04);
				break;
				
			case 5:
				SL_CanBmsMsgTransmit(STD_BMS_ACK05);
				break;
				
			case 6:
				SL_CanBmsMsgTransmit(STD_BMS_ACK06);
				break;	
			case 7:
				SL_CanBmsMsgTransmit(STD_BMS_ACK07);
				break;	
			case 8:// 多包发送
				SL_CanBmsMsgTransmit(STD_BMS_ACK08);
				break;	
			case 9: //设置硬件版本号			
//				DataFlashAtOnceSave.HwCode[0] = AndCanRxMsgNow.Data[1];
//				DataFlashAtOnceSave.HwCode[1] = AndCanRxMsgNow.Data[2];
				AtOnceSaveDataWrite();
			
				SL_CanBmsMsgTransmit(STD_BMS_ACK09);
				break;
				
			case 10:		// 多包发送
//				BmsLogIndex = BYTES_TO_INT(AndCanRxMsgNow.Data[2],AndCanRxMsgNow.Data[1]);		// 日志序号,低字节在前,从0开始,0表示最新的一条记录。
				SL_CanBmsMsgTransmit(STD_BMS_ACK10);
				break;
				
			case 11: //清除历史保护信息
//				if((AndCanRxMsgNow.Data[1] == 0xB1) && (AndCanRxMsgNow.Data[2] == 0xB2))
//				{
//					//BmsLogReset();
//					EfLogReset();
//					SL_CanBmsMsgTransmit(STD_BMS_ACK11);
//				}
				break;
			case 12: //RTC校准
#ifdef USE_MCU_RTC
			{
				RTC_TIME_S CalTime = {0};

				CalTime.year = AndCanRxMsgNow.Data[1];
				CalTime.month = AndCanRxMsgNow.Data[2];
				CalTime.week = AndCanRxMsgNow.Data[3];
				CalTime.day = AndCanRxMsgNow.Data[4];
				CalTime.hour = AndCanRxMsgNow.Data[5];
				CalTime.minute = AndCanRxMsgNow.Data[6];
				CalTime.second = AndCanRxMsgNow.Data[7];
				CalTime.hour_12_24 = 1;		// 24h format

				RtcTimeSet(&CalTime);
			}
#endif
				SL_CanBmsMsgTransmit(STD_BMS_ACK12);
				break;
			case 13: //查询电池包型号
				SL_CanBmsMsgTransmit(STD_BMS_ACK13);
				break;				
			default:
				break;	
				
		}
	}
}


void AndCanReceiveProcess(void)
{
	// 下线时，清空SwRxQueue
	if (0 == queue_pop_front(AndRxQueue, &AndCanRxMsgNow))
	{
		return;			// no data in queue
	}
	
	if (CanLoopTestCan1Rx(&AndCanRxMsgNow))   // CAN1/CAN2 环回测试帧拦截
	{
		return;
	}
	
	ComOverSleepTimer = 0;
	EnterSleepTimer = 0;				/* CAN1收到报文即重置休眠倒计时, 有通讯不休眠 */
	BatStatus.Bits.CanAlone = 0;
	MultiCanHold();   /* 主板(CAN1)有通讯，维持并包通讯，防止超时停发 */
	

	AndCanInfo.RxFlag = 1;

	SlCanRxMsgNow.StdId = AndCanRxMsgNow.StdId;


	SlCanBmsReceiveProcess();
	
#ifdef CAN_OTA_SL
	OtaSlReceiveProcess(AndCanRxMsgNow);
#endif

#ifdef CAN_UPGRADE_BW
	UpgradeBWMsgProcess(AndCanRxMsgNow);
#endif

	//厂测指令
#if 1
	if (BW_ID_EXT_PC == AndCanRxMsgNow.ExtId)
	{
		BwCanBmsReceiveProcess(AndCanRxMsgNow);
	}
#endif

}
void AndCanTransmitProcess(void)
{
	CanTxMessage QueueMsg;

	// 下线时，清空SwTxQueue
	if (BatStatus.Bits.Sleep || BatStatus.Bits.PowerOff || BatStatus.Bits.ShutDown)
	{
		AndCanInfo.TxPeriodTimer[0] = 0;
		AndCanInfo.TxPeriodTimer[1] = 0;
		AndCanInfo.TxPeriodTimer[2] = 0;
		AndCanInfo.TxPeriodTimer[3] = 0;
		AndCanInfo.TxPeriodTimer[4] = 0;
		AndCanInfo.TxPeriodTimer[5] = 0;
	}
	else if ( /*(AndCanInfo.BroadCaseTimer > 0)
			 &&*/ (0 == BMS_IS_UPGRADING()) )
	{
		if (AndCanInfo.TxPeriodTimer[1] > 300/TIMEBASE_LOOP)		// 200mS定时发送帧
		{
			AndCanInfo.TxPeriodTimer[1] = 0;

			SL_CanBmsMsgTransmit(STD_BMS_INFO1);

			SL_CanBmsMsgTransmit(STD_BMS_INFO2);
			SL_CanBmsMsgTransmit(STD_BMS_INFO3);
			SL_CanBmsMsgTransmit(STD_BMS_INFO4);
			// 屏蔽 CAN1 诊断帧: SL_CanMzStateDiagTransmit();
			// 屏蔽 CAN1 状态帧: SL_CanMtStateMsgTransmit();

#if 1
			/* V1.1 充电器通讯: 超时处理 */
			if(ChgTypeTimer)
			{
				ChgTypeTimer--;
				if(ChgTypeTimer == 0)
				{
					ChgType = 0x00;		// 充电器断开
				}
			}

			/* 充电器接入且非故障: 除本包外无其他电池包(未并包)时本包回复; CAN2并包正常时由地址最小的包回复 */
			if((ChgType != 0x00) && (ChgType != 0x5A) && ((ReadMtOkMark() != 0x5b /* 0x5b 并包正常标记 */) || (MultiCanAddr() == 1)))
			{
				SL_CanChgMsgTransmit();
			}
#endif
		}
	}
	else
	{
			//
	}
		
	// pop msg from queue
	if (0 == queue_pop_front(AndTxQueue, &QueueMsg))
	{
		return;			// no data in queue
	}

	if (CAN_TxSTS_NoMailBox == CAN_TransmitMessage(AND_CAN_DEV, &QueueMsg))
	{
		queue_push_front(AndTxQueue, &QueueMsg);
	}
}

void AndCanInit(void)
{
	AndHwCanInit();
	BwCanBmsRegister(AndTxQueue);
#ifdef CAN_UPGRADE_BW
	UpgradeBWRegister(AndTxQueue);
#endif
	TimerAndCanFlag = 0;

    AndCanInfo.BroadCaseTimer = BMS_CAN_BC_OUT_TIME;
    
    BatStatus.Bits.CanTO = 0;
    CanToTimer = 0; 
}


void AndCanProcess(void)
{
	static u8 LastSleep = 0;

	if (0==BatStatus.Bits.Sleep && 1==LastSleep)
	{
		CAN_5V_ON();
		CAN_VIO_ON();
		AndCanInit();
	}
	LastSleep = BatStatus.Bits.Sleep;
	
	if (AndCanInfo.RxFlag == 0)
	{
		AndCanInfo.RxOutTimer++;
		if (AndCanInfo.RxOutTimer > 5000)	// 5S
		{
			AndCanInfo.RxOutTimer = 0;
		}
	}
	else
	{
		AndCanInfo.RxFlag = 0;
		AndCanInfo.RxOutTimer = 0;
	}
}

void SlCanTimeOut(void)
{
	if (BatStatus.Bits.CanTO == 0)
	{
		CanToTimer++;
		if (CanToTimer > CAN_TIME_OUT_DELAY)
		{
			BatStatus.Bits.CanTO = 1;
			
			ClearEcuChgPluginState();
			ClearEcuSleepState();
			ClearEcuLockPowerState();
		}
	}
}


void AndCanCtrl(void)
{
	AndCanReceiveProcess();

	if (TimerAndCanFlag == 0)		// 1ms tick
		return;
	TimerAndCanFlag = 0;

	AndCanProcess();

	AndCanTransmitProcess();		// 先排空发送队列(含关机应答ACK01), 再判断关机

	if(BatStatus.Bits.PowerOff == 1) //关机不处理发送CAN数据
	{
		CanToTimer = 0;
		return;
	}

  	SlCanTimeOut();

}

#endif

#if 1
uint16_t CheckSum_CheckMemory_X(uint32_t checkAddr, uint32_t length)
{
    uint16_t crc_value = 0x0000;   
    uint16_t crc_byte;
    uint8_t *pos;

    pos = (uint8_t *)checkAddr;
    while (length--)     
    {  
        crc_byte = *pos++;  
        crc_value += crc_byte;
    }  
    return (crc_value) ;  
}

#endif

u8 ReadEcuChgPluginState(void)
{
	return Ecu_ChgPlugin;
}

u8 ReadEcuSleepState(void)
{
	return Ecu_Sleep;
}

u8 ReadEcuLockPowerState(void)
{
	return Ecu_LockPower;
}


void ClearEcuChgPluginState(void)
{
	 Ecu_ChgPlugin = 0x5A;
}

void ClearEcuSleepState(void)
{
	Ecu_Sleep = 0x5A;
}

void ClearEcuLockPowerState(void)
{
	Ecu_LockPower = 0x5A;
}

