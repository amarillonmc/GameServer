// CrywolfUtil.cpp: implementation of the CCrywolfUtil class.
//	GS-N	1.00.18	JPN	0x0056F8E0	-	Completed
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "NoticeRelay.h"
#include "MuMsg.h"
#include "CrywolfUtil.h"
#include "DSProtocol.h"
#include "MapServerManager.h"
#include "TNotice.h"
#include "..\common\classdef.h"
#include "LogProc.h"
#include "Gamemain.h"
#include "HitAndUp.h"

#if (GS_CASTLE==1)
//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CCrywolfUtil::CCrywolfUtil()
{
	return;
}

CCrywolfUtil::~CCrywolfUtil()
{
	return;
}


void CCrywolfUtil::SendMapServerGroupMsg(LPSTR lpszMsg, ...)
{
	if ( !lpszMsg )
		return;

	int id = lMsg.IndexOf(lpszMsg);
    if (id >= 0) {
        int value = 0;
        if (id >= MSGGET(12, 236) && id <= MSGGET(12, 239)) {
            va_list args;
            va_start(args, lpszMsg);
            value = va_arg(args, int);
            va_end(args);
        }
        SendMapCatalogNotice(g_MapServerManager.GetMapSvrGroup(), NoticeRelay(id, value));
        return;
    }
    char szBuffer[512] = "";
    va_list pArguments;

	va_start(pArguments, lpszMsg);
	vsprintf(szBuffer, lpszMsg, pArguments);
	va_end(pArguments);

	GS_GDReqMapSvrMsgMultiCast(g_MapServerManager.GetMapSvrGroup(), szBuffer);
}


void CCrywolfUtil::SendAllUserAnyData(LPBYTE lpMsg, int iSize)
{
	for ( int i=OBJ_STARTUSERINDEX;i<OBJMAX;i++)
	{
		if ( gObj[i].Connected == PLAYER_PLAYING )
		{
			if ( gObj[i].Type == OBJ_USER )
			{
				DataSend(i, lpMsg, iSize);
			}
		}
	}
}



namespace {
void sendCrywolfNotice(int type, bool mapOnly, const char *format, va_list args)
{
	if (!format || (type != 1 && type != 2))
		return;

	LocalizedNotice notice = LocalizedNotice::FormatV(type == 1 ? 10 : 0, format, args);
	if (type == 1)
		notice.SetStyle(1, 0, _ARGB(255, 255, 200, 80), 20);
	if (mapOnly)
		notice.SendMap(MAP_INDEX_CRYWOLF_FIRSTZONE);
	else
		notice.SendAll();
}
}

void CCrywolfUtil::SendAllUserAnyMsg(int iType, LPSTR lpszMsg, ...)
{
	va_list args;
	va_start(args, lpszMsg);
	sendCrywolfNotice(iType, false, lpszMsg, args);
	va_end(args);
}



void CCrywolfUtil::SendCrywolfUserAnyData(LPBYTE lpMsg, int iSize)
{
	for ( int i=OBJ_STARTUSERINDEX;i<OBJMAX;i++)
	{
		if ( gObj[i].Connected == PLAYER_PLAYING )
		{
			if ( gObj[i].Type == OBJ_USER )
			{
				if ( gObj[i].MapNumber == MAP_INDEX_CRYWOLF_FIRSTZONE )
				{
					DataSend(i, lpMsg, iSize);
				}
			}
		}
	}
}



void CCrywolfUtil::SendCrywolfUserAnyMsg(int iType, LPSTR lpszMsg, ...)
{
	va_list args;
	va_start(args, lpszMsg);
	sendCrywolfNotice(iType, true, lpszMsg, args);
	va_end(args);
}

#endif