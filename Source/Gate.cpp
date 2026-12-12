// ------------------------------
// Decompiled by Deathway
// Date : 2007-03-09
// ------------------------------
// Gate.cpp
// GS-N 0.99.60T 0x004FF2E0
//	GS-N	1.00.18	JPN	0x0052F200	-	Completed

#include "stdafx.h"
#include "gate.h"
#include "logproc.h"
#include "GameMain.h"
#include "GameServer.h"
#include "..\common\WzMemScript.h"
#include "..\include\readscript.h"
//#include "GameServerAuth.h"

CGate gGateC;


CGate::CGate ()
{
	return;
}


CGate::~CGate()
{
	return;
}


void CGate::Init()
{
	int n;

	for (n=0;n<MAX_GATES;n++)
	{
		this->m_This[n] = 0xFFFF;	// -1 NULL
		this->m_Level[n]=0;
	}
}


void CGate::SetGate(const int* fields)
{
	const int number = fields[0];
	if (number < 0 || number >= MAX_GATES || !MAX_MAP_RANGE(fields[2]) ||
		fields[7] < 0 || fields[7] >= MAX_GATES || fields[9] < 0 || fields[9] > 32767)
	{
		LogAddC(2, "[Gate] Invalid gate %d, map %d, target %d, level %d", number, fields[2], fields[7], fields[9]);
		return;
	}
	for (int i = 3; i <= 6; ++i)
	{
		if (fields[i] < 0 || fields[i] > 255)
		{
			LogAddC(2, "[Gate] Invalid coordinate in gate %d", number);
			return;
		}
	}

	m_This[number] = number;
	m_Flag[number] = fields[1];
	m_MapNumber[number] = fields[2];
	m_Sx[number] = fields[3];
	m_Sy[number] = fields[4];
	m_Ex[number] = fields[5];
	m_Ey[number] = fields[6];
	m_TargetGate[number] = fields[7];
	m_Dir[number] = fields[8];
	m_Level[number] = fields[9];
}

void CGate::Load(char* filename)
{
	Init();
	SMDFile = fopen(filename, "r");
	if (!SMDFile)
	{
		LogAdd("[%s] gate information load error", filename);
		return;
	}

	while (GetToken() == NUMBER)
	{
		int fields[10] = { (int)TokenNumber };
		for (int i = 1; i < 10; ++i)
		{
			if (GetToken() != NUMBER)
			{
				LogAddC(2, "[Gate] Incomplete gate %d in %s", fields[0], filename);
				fclose(SMDFile);
				return;
			}
			fields[i] = (int)TokenNumber;
		}
		SetGate(fields);
	}
	fclose(SMDFile);
	LogAdd("[%s] Gate information data load complete.", filename);
}

void CGate::Load(char* Buffer, int iSize)
{
	CWzMemScript script;
	script.SetBuffer(Buffer, iSize);
	Init();
	while (script.GetToken() == NUMBER)
	{
		int fields[10] = { script.GetNumber() };
		for (int i = 1; i < 10; ++i)
		{
			if (script.GetToken() != NUMBER)
			{
				LogAddC(2, "[Gate] Incomplete gate %d", fields[0]);
				return;
			}
			fields[i] = script.GetNumber();
		}
		SetGate(fields);
	}
	LogAdd("Gate information data load complete.");
}

BOOL CGate::GetArrivalRect(int gate, int map, RECT& bounds) const
{
	if (gate <= 0 || gate >= MAX_GATES || m_This[gate] != gate ||
		m_MapNumber[gate] != map || m_TargetGate[gate] != 0)
		return FALSE;

	SetRect(&bounds, m_Sx[gate], m_Sy[gate], m_Ex[gate], m_Ey[gate]);
	return TRUE;
}

BOOL CGate::IsGate(int GateNumber)
{
	if ( (GateNumber < 0) || (GateNumber > MAX_GATES-1) )
	{
		LogAdd(lMsg.Get(MSGGET(1, 195)), GateNumber, __FILE__, __LINE__);
		return 0;
	}

	if ( this->m_This[GateNumber] != GateNumber )
	{
		LogAdd( lMsg.Get(MSGGET(1, 196)), __FILE__, __LINE__);
		return 0;
	}

	return 1;
}



int CGate::GetGate(int mgt, short& x, short& y, BYTE& MapNumber, BYTE& dir, short& Level)
{
	int gt=0;
	int tx=0;
	int ty=0;
	int loopcount=0;
	BYTE attr=0;
	
	if (this->IsGate(mgt) == 0)
	{
		return -1;
	}

	gt=this->m_TargetGate[mgt];
	if ( gt == 0 )
	{
		gt=mgt;	// This is for M Key
	}
	if (this->IsGate(gt) == 0) return -1;
	
	if (!MapNumberCheck(m_MapNumber[gt]))
		return -1;
	if (m_MapNumber[gt] >= FIRST_CUSTOM_MAP)
	{
		RECT bounds;
		if (!GetArrivalRect(gt, m_MapNumber[gt], bounds) ||
			!MapC[m_MapNumber[gt]].FindArrival(bounds, x, y))
			return -1;
		MapNumber = m_MapNumber[gt];
		dir = m_Dir[gt];
		Level = m_Level[gt];
		return gt;
	}

	loopcount=10;
	while ( loopcount-- != 0 )
	{
		// For X coords
		if ( (this->m_Ex[gt] - this->m_Sx[gt]) > 0 )
		{
			tx = this->m_Sx[gt] + ( rand() % ( this->m_Ex[gt] - this->m_Sx[gt] ) );	// Choose any X position between XBegin and XEnd
		}
		else
		{
			tx = this->m_Sx[gt];	// If there is a mistake while putting values in gate.txt
		}
		// For Y coords
		if ( (this->m_Ey[gt] - this->m_Sy[gt]) > 0 )
		{
			ty = this->m_Sy[gt] + ( rand() % ( this->m_Ey[gt] - this->m_Sy[gt] ) );	// Choose any Y position between YBegin and YEnd
		}
		else
		{
			ty = this->m_Sy[gt];	// If there is amistake while putting values in gate.txt
		}

		attr = MapC[this->m_MapNumber[gt]].GetAttr(tx, ty);

		if ( (attr&4) != 4 && (attr&2) != 2 && (attr&8) != 8 )
		{
			break;
		}
	}

	x = tx;
	y = ty;
	MapNumber = this->m_MapNumber[gt];
	dir = this->m_Dir[gt];
	Level = this->m_Level[gt];
	return gt;

}
			

int CGate::GetLevel(int GateNumber)
{
	if (GateNumber < 0 || GateNumber > MAX_GATES-1 )
	{
		LogAdd(lMsg.Get(MSGGET(1, 195)), GateNumber, __FILE__, __LINE__);
		return -1;
	}

	return this->m_Level[GateNumber];
}



BOOL CGate::IsInGate(int aIndex, int GateNumber)
{
	LPOBJ lpObj = &gObj[aIndex];

	if ( this->IsGate(GateNumber) == FALSE )
	{
		return false;
	}

	int level = this->m_Level[GateNumber];

	if (lpObj->Class == CLASS_MAGICGLADIATOR || 
		lpObj->Class == CLASS_DARKLORD ||
		lpObj->Class == CLASS_RAGEFIGHTER )
	{
		if ( level > 0 )
		{
			level = level / 3 * 2;
		}
	}

	if ( lpObj->Level < level )
	{
		return FALSE;
	}

	if ( lpObj->MapNumber != this->m_MapNumber[GateNumber] )
	{
		return FALSE;
	}

	if ( lpObj->X < this->m_Sx[GateNumber]-5 || lpObj->X > this->m_Ex[GateNumber]+5 || lpObj->Y < this->m_Sy[GateNumber]-5 || lpObj->Y > this->m_Ey[GateNumber]+5 )
	{
		return FALSE;
	}

	return true;
}

BOOL CGate::CheckGateLevel(int aIndex, int GateNumber)
{
	LPOBJ lpObj = &gObj[aIndex];

	if ( this->IsGate(GateNumber) == FALSE )
	{
		return false;
	}

	int level = this->m_Level[GateNumber];

	if (lpObj->Class == CLASS_MAGICGLADIATOR || 
		lpObj->Class == CLASS_DARKLORD ||
		lpObj->Class == CLASS_RAGEFIGHTER)
	{
		if ( level > 0 )
		{
			level = (level/3)*2;
		}
	}

	if ( lpObj->Level < level )
	{
		return false;
	}

	return true;
}
