#include "stdafx.h"
#include "..\common\MyWinsockBase.h"
#include "wsJoinServerCli.h"
#include "GameServer.h"
#include "GameMain.h"
#include "DBSockMng.h"
#include "SCFExDBProtocol.h"
#include "logproc.h"
#include "..\common\winutil.h"
#include "event.h"
#include "EDSProtocol.h"
#include "SCFExDB_Defines.h"


void EProtocolCore(BYTE protoNum, LPBYTE aRecv)
{
	BYTE pResult[256] = {0};
	memcpy(&pResult[0],&aRecv[0],3);
	memcpy(&pResult[4],&aRecv[4],(aRecv[1]-1-3));
	pResult[1] -= 1;
	pResult[2] = aRecv[3];
	EventChipEventProtocolCore(pResult[2],(LPBYTE)pResult,pResult[2]);
}

bool EProtocolSendTransform(char* aSend)
{
	const unsigned int size = (BYTE)aSend[1];
	if (size < 4 || size > 254)
		return false;
	char pSend[256] = {};
	// Replace only the header padding. Keep TT's trailing link byte zero.
	memcpy(pSend, aSend, size);
	pSend[1] = (char)(size + 1);
	pSend[2] = SCFExDB_GSSend_EProtocol;
	pSend[3] = aSend[2];
	return cDBSMng.Send(pSend, size + 1) != 0;
}