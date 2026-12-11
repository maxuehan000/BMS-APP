//#include "string.h"
//#include "User.h"
//#include "mcuhal.h"
//#include "dataflash.h"
//#include "AfeModule.h"
//#include "gotoboot.h"
//#include "soc.h"
#include "board.h"
#define DATA_CRC_VERIFY


/***********************************************************************************************************/
XRAM StrDataFlashAtOnceSave  DataFlashAtOnceSave;         //立即调用保存的数据
XRAM StrDataFlashPowerDownSave DataFlashPowerDownSave;    //掉电时保存的数据
static u8 DataLogSaveFlag = 0;

/*****************************************************************************
 函 数 名  : CrcCalc
 功能描述  : CRC计算
 输入参数  : u8 *crcBuf  
             u16 nSize     
 返 回 值  : 
*****************************************************************************/
static u32 CrcCalc(u8 *pCrcBuf, u16 Size)
{
	u16 i;
	u32 crc;

	crc = 0x12345678;	// 0x12345678 CRC初值(累加和校验)
	for (i=0; i<Size; i++)
	{
		crc += *(pCrcBuf+i);
	}

	return crc;
}

/* CRC covers all bytes before the Crc field. Use the Crc field offset
   (not sizeof-4) so the checksum stays correct if the struct changes. */
#define AT_ONCE_SAVE_CRC_LEN	((u16)((u8 *)&DataFlashAtOnceSave.Crc - (u8 *)&DataFlashAtOnceSave))

/*****************************************************************************
 函 数 名  : AtOnceSaveDataCmp
 功能描述  : 比较 Flash 已保存内容与待写入数据是否一致
 输入参数  : void
 返 回 值  : 1:内容一致  0:存在差异
*****************************************************************************/
static u8 AtOnceSaveDataCmp(void)
{
	u16 i;
	u16 len = (u16)(sizeof(DataFlashAtOnceSave) / 4);
	volatile u32 *pFlash = (volatile u32 *)(FLASH_DATA_BASE_ADDR + AT_ONCE_SAVE_ADDR);
	u32 *pData = (u32 *)&DataFlashAtOnceSave;

	for (i = 0; i < len; i++)
	{
		if (pFlash[i] != pData[i])
		{
			return 0;			// 存在差异，需要写入
		}
	}

	return 1;					// 内容一致，跳过重复擦写
}

/*****************************************************************************
 函 数 名  : AtOnceSaveDataWrite
 功能描述  : 立即保存数据的写入
 输入参数  : AT_ONCE_SAVE_ADDR 立即保存数据结构首址   DataFlashAtOnceSave  立即保存的数据
 返 回 值  : DataFlashAtOnceSave  立即保存的数据
*****************************************************************************/
void AtOnceSaveDataWrite(void)
{
#ifdef DATA_CRC_VERIFY
	DataFlashAtOnceSave.Crc = CrcCalc((u8 *)&DataFlashAtOnceSave, AT_ONCE_SAVE_CRC_LEN);
#endif

	/* 写入比对：Flash 已存内容与待写数据一致时不重复擦写，延长 Flash 寿命 */
	if (AtOnceSaveDataCmp())
	{
		return;
	}

	HwDataUnlock();
	HwDataPageWrite(AT_ONCE_SAVE_ADDR, (u32 *)&DataFlashAtOnceSave,	sizeof(DataFlashAtOnceSave)/4); //调用此代码必须保证地址范围在一个page内
	HwDataLock();
}
/*****************************************************************************
 函 数 名  : AtOnceSaveDataRead
 功能描述  : 立即保存数据的读取
 输入参数  : AT_ONCE_SAVE_ADDR 立即保存数据结构首址   DataFlashAtOnceSave  立即保存的数据
 返 回 值  : DataFlashAtOnceSave  立即保存的数据
*****************************************************************************/
void AtOnceSaveDataRead(void)
{
	HwDataRead(AT_ONCE_SAVE_ADDR, (u32 *)&DataFlashAtOnceSave, sizeof(DataFlashAtOnceSave)/4);
#ifdef DATA_CRC_VERIFY
	if (DataFlashAtOnceSave.Crc != CrcCalc((u8 *)&DataFlashAtOnceSave, AT_ONCE_SAVE_CRC_LEN))
	{
		memset((u8 *)&DataFlashAtOnceSave, 0, sizeof(DataFlashAtOnceSave));
	}
#endif

}
/*****************************************************************************
 函 数 名  : PowerDownSaveDataWrite
 功能描述  : 掉电保存数据的写入
 输入参数  : POWER_DOWN_SAVE_ADDR 掉电保存数据结构首址   DataFlashPowerDownSave  掉电保存的数据
 返 回 值  : DataFlashPowerDownSave  掉电保存的数据
*****************************************************************************/
static u8 PowerDownSaveDataCmp(void)
{
	u16 i;
	u16 len = (u16)(sizeof(DataFlashPowerDownSave) / 4);
	volatile u32 *pFlash = (volatile u32 *)(FLASH_DATA_BASE_ADDR + POWER_DOWN_SAVE_ADDR);
	u32 *pData = (u32 *)&DataFlashPowerDownSave;

	for (i = 0; i < len; i++)
	{
		if (pFlash[i] != pData[i])
		{
			return 0;			// 存在差异，需要写入
		}
	}
	return 1;					// 内容一致，跳过重复擦写
}

void PowerDownSaveDataWrite(void)
{
#ifdef DATA_CRC_VERIFY
	DataFlashPowerDownSave.Crc = CrcCalc(((u8 *)&DataFlashPowerDownSave)+4, sizeof(DataFlashPowerDownSave)-8);	// BootMark 4字节不纳入校验
#endif

	/* 写入比对：Flash 已存内容与待写数据一致时不重复擦写，延长 Flash 寿命 */
	if (PowerDownSaveDataCmp())
	{
		return;
	}

	HwDataUnlock();
	HwDataPageWrite(POWER_DOWN_SAVE_ADDR, (u32 *)&DataFlashPowerDownSave, sizeof(DataFlashPowerDownSave)/4); //调用此代码必须保证地址范围在一个page内
	HwDataLock();
}
/*****************************************************************************
 函 数 名  : PowerDownSaveDataRead
 功能描述  : 掉电保存数据的读取
 输入参数  : POWER_DOWN_SAVE_ADDR 掉电保存数据结构首址   DataFlashPowerDownSave  掉电保存的数据
 返 回 值  : DataFlashPowerDownSave  掉电保存的数据
*****************************************************************************/
void PowerDownSaveDataRead(void)
{
	HwDataRead(POWER_DOWN_SAVE_ADDR, (u32 *)&DataFlashPowerDownSave, sizeof(DataFlashPowerDownSave)/4);
#ifdef DATA_CRC_VERIFY
	if (DataFlashPowerDownSave.Crc != CrcCalc(((u8 *)&DataFlashPowerDownSave)+4, sizeof(DataFlashPowerDownSave)-8))
	{
		memset((u8 *)&DataFlashPowerDownSave, 0, sizeof(DataFlashPowerDownSave));
	}
#endif
}

/*****************************************************************************
 函 数 名  : DataRecInit
 功能描述  : 数据记录初始化
 输入参数  : void
 返 回 值  :
*****************************************************************************/
void DataRecInit(void)
{
	AtOnceSaveDataRead();							// 读取DATAFLASH保存的数据
	PowerDownSaveDataRead();
//	UserLogInit();

	DataFlashPowerDownSave.BootMark = 0;

	if (DataFlashPowerDownSave.PowerMark != POWEROFF_MARK)
	{
		DataFlashPowerDownSave.Soc.Ocv = 0;
		DataFlashPowerDownSave.DisUVLock = 0;
		DataFlashPowerDownSave.DisOTLock = 0;
		DataFlashPowerDownSave.ChgOTLock = 0;
	}

	if (DataFlashPowerDownSave.DisUVLock == UV_LOCKED_MARK)
	{
		BatStatus.Bits.DisUV = 1;
	}
	
	DataFlashPowerDownSave.PowerMark = POWERON_MARK;
	
	PowerDownSaveDataWrite();
}

/*****************************************************************************
 函 数 名  : DataLogPwrOffSave
 功能描述  : 掉电保存数据 Flag {0:禁止重复写入 Flag=1:允许重复写入}
 输入参数  : Flag {0:禁止重复写入 Flag=1:允许重复写入}
 返 回 值  :
*****************************************************************************/
void DataLogPwrOffSave(u8 Flag)
{
	if(Flag == 0)				// Flag=0:禁止重复写入  Flag=1:允许重复写入
	{
		if(DataLogSaveFlag)		// 防止重复写入
		{
			return;
		}
		DataLogSaveFlag = 1;
	}

	DataFlashPowerDownSave.PowerMark = POWEROFF_MARK;
	PowerDownSaveDataWrite();
}

void DataLogPwrOnRecord(void)
{
	if (POWEROFF_MARK == DataFlashPowerDownSave.PowerMark)
	{
		DataFlashPowerDownSave.PowerMark = POWERON_MARK;
		PowerDownSaveDataWrite();

		DataLogSaveFlag = 0;
	}
}
