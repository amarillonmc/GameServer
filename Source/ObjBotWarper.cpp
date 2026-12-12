#include "stdafx.h"
#include "GameServer.h"
#include "LogProc.h"
#include "GameMain.h"
#include "User.h"
#include "SCFExDBProtocol.h"
#include "ObjBotWarper.h"
#include "SCFVipShop.h"
#include "ObjUseSkill.h"
#include "DevilSquare.h"
#include "BloodCastle.h"
#include "ChaosCastle.h"
#include "..\common\winutil.h"
#include "..\include\readscript.h"
#include "..\common\SetItemOption.h"
#include "MoveCommand.h"
#include "MapServerManager.h"
#include "SProtocol.h"


#if (PACK_EDITION>=3)

ObjBotWarper BotWarper;

void ObjBotWarper::Read(char * FilePath)
{
	if(this->Enabled == true)
	{
		for(int botNum=0;botNum<MAX_BOTWARPER;botNum++)
		{
			if(this->bot[botNum].Enabled == true)
			{
				int bIndex = this->bot[botNum].index;
				if(gObjIsConnected(bIndex) == TRUE)
				{
					gObjDel(bIndex);
				}
			}
		}
	}
	for(int i=0;i<MAX_BOTWARPER;i++)
	{
		this->bot[i].index = -1;
		this->bot[i].Warp_Map = 255;
		this->bot[i].Enabled = false;
		for(int j=0;j<9;j++)
			this->bot[i].body[j].num =-1;
	}

	this->Enabled = FALSE;
	int Token;
	SMDFile = fopen(FilePath, "r");

	if ( SMDFile == NULL )
	{
		MsgBox("BotWarper data load error %s", FilePath);
		return;
	}

	while ( true )
	{
		int iType = GetToken();
		
		if ( iType == 1 )
		{
			while(true)
			{
				Token = GetToken();
				if ( strcmp("end", TokenString) == 0 )
				{
					break;
				}

				int BotNum = TokenNumber;
				if(BotNum < 0 || BotNum > MAX_BOTWARPER-1)
				{
					MsgBox("BotWarper error: BotPetIndex:%d out of range!", BotNum);
					return;
				}

				Token = GetToken();
				this->bot[BotNum].Class = TokenNumber;

				Token = GetToken();
				this->bot[BotNum].OnlyVip = TokenNumber;

				Token = GetToken();
				this->bot[BotNum].VipMoney = TokenNumber;

				Token = GetToken();
				this->bot[BotNum].Zen = TokenNumber;

				Token = GetToken();
				this->bot[BotNum].MinLevel = TokenNumber;

				Token = GetToken();
				this->bot[BotNum].MinReset = TokenNumber;

				Token = GetToken();
				strncpy_s(this->bot[BotNum].Name, TokenString, _TRUNCATE);

				Token = GetToken();
				this->bot[BotNum].Map = MAX_MAP_RANGE(TokenNumber) ? (BYTE)TokenNumber : 255;

				Token = GetToken();
				this->bot[BotNum].X = TokenNumber;

				Token = GetToken();
				this->bot[BotNum].Y = TokenNumber;

				Token = GetToken();
				this->bot[BotNum].Dir = TokenNumber;

				this->bot[BotNum].Enabled = true;

				this->Enabled = true;
			}
		}
		
		iType = GetToken();
		iType = TokenNumber;
		if ( iType == 2 )
		{
			while(true)
			{
				Token = GetToken();
				if ( strcmp("end", TokenString) == 0 )
				{
					break;
				}

				int BotNum = TokenNumber;
				if(BotNum < 0 || BotNum > MAX_BOTWARPER-1)
				{
					MsgBox("BotWarper error: BotPetIndex:%d doesnt exist", BotNum);
					return;
				}
				if(this->bot[BotNum].Enabled == false)
				{	
					MsgBox("BotWarper error: BotPetIndex:%d doesnt exist", BotNum);
					return;
				}
				Token = GetToken();
				int Slot = TokenNumber;
				
				if(Slot < 0 || Slot > 8)
				{	
					MsgBox("BotWarper error: Min Slot 0 ; Max Slot 8");
					return;
				}

				Token = GetToken();
				int iType = TokenNumber;

				Token = GetToken();
				int iIndex = TokenNumber;

				this->bot[BotNum].body[Slot].num = ITEMGET(iType,iIndex);

				Token = GetToken();
				this->bot[BotNum].body[Slot].level = TokenNumber;

				Token = GetToken();
				this->bot[BotNum].body[Slot].opt = TokenNumber;

				this->bot[BotNum].body[Slot].Enabled = true;
			}
		}
		
		iType = GetToken();
		iType = TokenNumber;
		if ( iType == 3 )
		{
			while(true)
			{
				Token = GetToken();
				if ( strcmp("end", TokenString) == 0 )
				{
					break;
				}

				int BotNum = TokenNumber;
				if(BotNum < 0 || BotNum > MAX_BOTWARPER-1)
				{
					MsgBox("BotWarper error: BotPetIndex:%d doesnt exist", BotNum);
					return;
				}
				if(this->bot[BotNum].Enabled == false)
				{	
					MsgBox("BotWarper error: BotPetIndex:%d doesnt exist", BotNum);
					return;
				}

				Token = GetToken();
				this->bot[BotNum].Warp_Map = MAX_MAP_RANGE(TokenNumber) ? (BYTE)TokenNumber : 255;

				Token = GetToken();
				this->bot[BotNum].Warp_X = TokenNumber;

				Token = GetToken();
				this->bot[BotNum].Warp_Y = TokenNumber;
			}
		}
		break;
	}

	LogAddTD("[BotWarper] - %s file is Loaded",FilePath);
	fclose(SMDFile);
}

void ObjBotWarper::MakeBot()
{
	if(this->Enabled == true)
	{
		for(int botNum=0;botNum<MAX_BOTWARPER;botNum++)
		{
			if(this->bot[botNum].Enabled == true)
			{
				if (!g_MapServerManager.CheckMapCanMove(bot[botNum].Map))
					continue;
				if (!MapNumberCheck(bot[botNum].Warp_Map))
				{
					LogAddC(2, "[BotWarper] Bot %d disabled: unavailable map %d", botNum, bot[botNum].Warp_Map);
					continue;
				}

				int result = gObjAddCallMon();

				if(result >= 0)
				{
					this->bot[botNum].index = result;
					gObj[result].m_PosNum = (WORD)-1;
					gObj[result].X = this->bot[botNum].X;
					gObj[result].Y = this->bot[botNum].Y;
					gObj[result].m_OldX = this->bot[botNum].X;
					gObj[result].m_OldY = this->bot[botNum].Y;
					gObj[result].TX = this->bot[botNum].X;
					gObj[result].TY = this->bot[botNum].Y;
					gObj[result].MTX = this->bot[botNum].X;
					gObj[result].MTY = this->bot[botNum].Y;
					gObj[result].Dir = this->bot[botNum].Dir;
					gObj[result].MapNumber = this->bot[botNum].Map;
					gObj[result].Live = TRUE;
					gObj[result].PathCount = 0;
					gObj[result].IsBot = 10;
					gObjSetMonster(result,this->bot[botNum].Class,"PetBot");

					gObj[result].ChangeUP = this->bot[botNum].Class & 0x07;	// Set Second Type of Character
					gObj[result].Class = this->bot[botNum].Class;
					gObj[result].Level = 400;
					gObj[result].Life = 1;
					gObj[result].MaxLife = 2;
					gObj[result].Mana = 1;
					gObj[result].MaxMana = 2;
					gObj[result].Experience = 0;
					gObj[result].DbClass = this->bot[botNum].Class;
					
					gObj[result].pInventory = new CItem[INVENTORY_NORMAL_SIZE];
					gObj[result].pInventoryMap = new BYTE[INVENTORY_NORMAL_SIZE];
					for (int i=0;i<INVENTORY_NORMAL_SIZE;i++)
						gObj[result].pInventory[i].Clear();
					memset(gObj[result].pInventoryMap, (BYTE)-1, INVENTORY_NORMAL_SIZE);

					strncpy(gObj[result].Name,this->bot[botNum].Name,sizeof(gObj[result].Name));


					for(int i=0;i<9;i++)
					{
						if(this->bot[botNum].body[i].num >= 0 && this->bot[botNum].body[i].Enabled == true)
						{
							CItem item;
							item.m_Level = this->bot[botNum].body[i].level;
							item.m_SkillOption = 0;
							item.m_LuckOption = 1;
							item.m_Z28Option = this->bot[botNum].body[i].opt;
							item.m_Durability = 255.0f;
							item.m_JewelOfHarmonyOption = 0;
							item.m_ItemOptionEx = 0;
							item.m_ItemSlot1 = 0;
							item.m_ItemSlot2 = 0;
							item.m_ItemSlot3 = 0;
							item.m_ItemSlot4 = 0;
							item.m_ItemSlot5 = 0;
							item.Convert(this->bot[botNum].body[i].num,item.m_SkillOption,item.m_LuckOption,item.m_Z28Option,0,0,item.m_ItemOptionEx,3);

							gObj[result].pInventory[i].m_SkillOption = item.m_SkillOption;
							gObj[result].pInventory[i].m_LuckOption = item.m_LuckOption;
							gObj[result].pInventory[i].m_Z28Option = item.m_Z28Option;
							gObj[result].pInventory[i].m_JewelOfHarmonyOption = item.m_JewelOfHarmonyOption;
							gObj[result].pInventory[i].m_ItemOptionEx = item.m_ItemOptionEx;

							item.m_Number = 0;
							
							gObjInventoryInsertItemPos(gObj[result].m_Index,item,i,0);
						}
					}
					
					gObj[result].Inventory1 = gObj[result].pInventory;
					gObj[result].InventoryMap1 = gObj[result].pInventoryMap;
					gObjMakePreviewCharSet(result);

					gObj[result].m_AttackType = 0;
					gObj[result].BotSkillAttack = 0;					

					gObj[result].m_Attribute = 100;
					gObj[result].TargetNumber = (WORD)-1;
					gObj[result].m_ActState.Emotion = 0;
					gObj[result].m_ActState.Attack = 0;
					gObj[result].m_ActState.EmotionCount = 0;
					gObj[result].PathCount = 0;
					gObj[result].BotPower = 0;
					gObj[result].BotDefense = this->bot[botNum].OnlyVip;
					gObj[result].BotLife = 1;
					gObj[result].BotMaxLife = 1;
					
					gObj[result].BotLvlUpDefense = 1;
					gObj[result].BotLvlUpPower = 1;
					gObj[result].BotLvlUpLife = 1;
					gObj[result].BotLvlUpMana = 1;
					gObj[result].BotLvlUpExp = 1;
					gObj[result].BotLvlUpMaxLevel = 1;

					gObj[result].m_MoveRange = 1;
					gObj[result].BotFollowMe = 0;
					gObj[result].NextExp = gLevelExperience[gObj[result].Level];

					GCRecallMonLife(gObj[result].m_RecallMon,gObj[result].MaxLife,gObj[result].Life);

					ChatSend(&gObj[result],"I'll Warp you!");
					GCActionSend(&gObj[result],AT_SALUTE1,result,result);
				}
			}
		}
	}
}


int ObjBotWarper::GetBotIndex(int aIndex)
{
	for(int i=0;i<MAX_BOTWARPER;i++)
	{
		if(this->bot[i].Enabled == true)
		{
			if(this->bot[i].index == aIndex)
				return i;
		}
	}
	return -1;
}

bool ObjBotWarper::GetDestination(int number, short& x, short& y) const
{
	if (number < 0 || number >= MAX_BOTWARPER || !bot[number].Enabled)
		return false;
	const botWarperStruct& warp = bot[number];
	if (!MapNumberCheck(warp.Warp_Map))
		return false;

	x = warp.Warp_X;
	y = warp.Warp_Y;
	if (warp.Warp_Map >= FIRST_CUSTOM_MAP)
	{
		// Prefer the configured point, including town safe zones.
		MapClass& map = MapC[warp.Warp_Map];
		if (!(map.GetAttr(x, y) & (2 | 4 | 8)))
			return true;
		RECT bounds = { max(0, x-4), max(0, y-4), min(255, x+4), min(255, y+4) };
		return map.FindArrival(bounds, x, y) != FALSE;
	}

	for (int i = 0; i < 50; ++i)
	{
		int tx = warp.Warp_X + rand()%9 - 4;
		int ty = warp.Warp_Y + rand()%9 - 4;
		if (tx >= 0 && tx <= 255 && ty >= 0 && ty <= 255 &&
			gObjCheckTeleportAreaByMap(warp.Warp_Map, tx, ty))
		{
			x = tx;
			y = ty;
			break;
		}
	}
	return true;
}

BOOL ObjBotWarper::TradeOpen(int index, int nindex)
{
	if ( gObjIsConnectedGP(index) == FALSE )
	{
		LogAddC(2, "error-L3 [%s][%d]", __FILE__, __LINE__);
		return 0;
	}
	if(gObjIsConnected(nindex) == 0)
	{
		return 0;
	}

	int number = this->GetBotIndex(nindex);
	if(number == -1)
		return 0;

	char sbuf[512]={0};
	LPOBJ lpObj = &gObj[index];
	LPOBJ lpBot = &gObj[nindex];
	if (lpObj->MapNumber != lpBot->MapNumber || gObjCalDistance(lpObj, lpBot) > 5)
		return 1;

	if(this->bot[number].OnlyVip == 1 && gObj[index].Vip == 0)
	{
		ChatTargetSend(&gObj[this->bot[number].index],"I only warp VIP Players!",index);
		return 1;
	}
	if(this->bot[number].Zen > gObj[index].Money)
	{
		LocalizedNotice(0x01, MSGGET(14, 160), this->bot[number].Zen).SendTo(lpObj->m_Index);
		return 1;		
	}
	if(this->bot[number].VipMoney > gObj[index].VipMoney)
	{
		wsprintf(sbuf,"You Need %d VipMoney",this->bot[number].VipMoney);
		GCServerMsgStringSend(sbuf ,lpObj->m_Index, 0x01);
		return 1;
	}
	
	if(gObj[index].Level < this->bot[number].MinLevel)
	{
		wsprintf(sbuf,"You Need to be level %d at least",this->bot[number].MinLevel);
		ChatTargetSend(&gObj[this->bot[number].index],sbuf,index);
		return 1;
	}
	
	if(gObj[index].Resets < this->bot[number].MinReset)
	{
		wsprintf(sbuf,"You Need to have %d resets at least",this->bot[number].MinReset);
		ChatTargetSend(&gObj[this->bot[number].index],sbuf,index);
		return 1;
	}


	short addx, addy;
	int m_check1 = gMoveCommand.CheckMainToMove(lpObj);
	int m_check2 = gMoveCommand.CheckEquipmentToMove(lpObj,bot[number].Warp_Map);
	int m_check3 = gMoveCommand.CheckInterfaceToMove(lpObj);

	if(m_check1 == false
		|| m_check2 == false
		|| m_check3 == false || !GetDestination(number, addx, addy))
	{

		LocalizedNotice(1, 1254).SendTo(lpObj->m_Index);
		ChatTargetSend(&gObj[this->bot[number].index],"I cant warp you there!",index);
		return 1;
	}

	ChatTargetSend(&gObj[this->bot[number].index],"I will warp you!",index);

	if(this->bot[number].Zen > 0)
	{
		gObj[index].Money -= this->bot[number].Zen;
		::GCMoneySend(index, gObj[index].Money);
	}
	if(this->bot[number].VipMoney > 0)
	{
		char tmp[256];
		gObj[index].VipMoney -= this->bot[number].VipMoney;
		gObj[index].AccountExtraInfoModified = 1;
		wsprintf(tmp,"VipMoney = %d",gObj[index].VipMoney);
		GCServerMsgStringSend(tmp,index, 1);
	}

	if(lpObj->MapNumber != this->bot[number].Warp_Map)
	{
		short sSvrCode = g_MapServerManager.CheckMoveMapSvr(lpObj->m_Index,this->bot[number].Warp_Map,lpObj->m_sPrevMapSvrCode);

		if(sSvrCode != gGameServerCode)
		{
			if(sSvrCode == -1)
			{
				LogAddC(2,"[MapServerMng] Map Server Move Fail : CheckMoveMapSvr() == -1 [%s][%s] (%d)",lpObj->AccountID,lpObj->Name,lpObj->m_Index);
				return 1;
			}

			if(lpObj->m_bPShopOpen == 1)
			{
				LogAddC(2,"[MapServerMng] Map Server Move Fail : m_bPShopOpen == 1 [%s][%s] (%d)",lpObj->AccountID,lpObj->Name,lpObj->m_Index);
				return 1;
			}

			GJReqMapSvrMove(lpObj->m_Index,sSvrCode,this->bot[number].Warp_Map,addx,addy);
			LogAddTD("[MapServerMng] Request to Move Map Server : (%d) - [%s][%s] (%d)",sSvrCode,lpObj->AccountID,lpObj->Name,lpObj->m_Index);
			return 1;
		}
	}
	
	lpObj->SkillRecallParty_Time = 3;
	lpObj->SkillRecallParty_MapNumber = this->bot[number].Warp_Map;
	lpObj->SkillRecallParty_X = addx;
	lpObj->SkillRecallParty_Y = addy;

	return 1;
}

#endif