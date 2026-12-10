#include "stdafx.h"
#include "AccountRegistration.h"
#include "user.h"
#include "GameMain.h"
#include "giocp.h"

namespace {
volatile LONG registrationEnabled;
volatile LONG nextRequestId;
SRWLOCK pendingLock = SRWLOCK_INIT;

struct PendingRegistration {
    DWORD id;
    DWORD started;
};
PendingRegistration pending[OBJMAX];

void ClientResult(int index, BYTE subcode, BYTE result)
{
    BYTE reply[] = {0xC1, 5, 0xF1, subcode, result};
    DataSend(index, reply, sizeof(reply));
}

bool AtLogin(int index)
{
    return index >= OBJ_STARTUSERINDEX && index < OBJMAX &&
        gObj[index].Type == OBJ_USER && gObj[index].Connected == PLAYER_CONNECTED &&
        !gObj[index].LoginMsgSnd;
}
}

void TTRegistrationNewConnection(int index)
{
    AcquireSRWLockExclusive(&pendingLock);
    pending[index].id = 0;
    ReleaseSRWLockExclusive(&pendingLock);
}

void TTRegistrationSetCapability(bool enabled)
{
    InterlockedExchange(&registrationEnabled, enabled ? 1 : 0);
}

void TTRegistrationClientRequest(int index, BYTE* packet, int size, bool encrypted)
{
    if (!AtLogin(index) || size < 4 || packet[0] != 0xC1) return;
    const bool enabled = registrationEnabled && wsJServerCli.GetConnect() && JoinServerConnected;
    if (packet[3] == TTRegisterClientCapability) {
        if (size == 4 && packet[1] == 4) ClientResult(index, packet[3], enabled ? 1 : 0);
        return;
    }

    if (!encrypted || size != 4 + sizeof(TTRegistrationFields) || packet[1] != size) {
        ClientResult(index, TTRegisterClient, TTRegisterInvalid);
        return;
    }
    TTRegisterAtJoin request = {0xC1, sizeof(request), TTRegisterLink};
    memcpy(&request.fields, packet + 4, sizeof(request.fields));
    SecureZeroMemory(packet + 4, sizeof(request.fields));
    if (!enabled) {
        SecureZeroMemory(&request.fields, sizeof(request.fields));
        ClientResult(index, TTRegisterClient, TTRegisterDisabled);
        return;
    }

    request.index = static_cast<WORD>(index);
    strcpy_s(request.ip, gObj[index].Ip_addr);
    const DWORD now = GetTickCount();
    AcquireSRWLockExclusive(&pendingLock);
    if (!pending[index].id || now - pending[index].started >= 30000) {
        do { request.requestId = InterlockedIncrement(&nextRequestId); } while (!request.requestId);
        pending[index].id = request.requestId;
        pending[index].started = now;
    }
    ReleaseSRWLockExclusive(&pendingLock);
    if (!request.requestId) {
        SecureZeroMemory(&request.fields, sizeof(request.fields));
        ClientResult(index, TTRegisterClient, TTRegisterThrottled);
        return;
    }

    const BOOL sent = wsJServerCli.DataSend(reinterpret_cast<char*>(&request), sizeof(request));
    SecureZeroMemory(&request.fields, sizeof(request.fields));
    if (!sent) {
        TTRegisterJoinResult failure = {0xC1, sizeof(failure), TTRegisterLink,
            request.index, request.requestId, TTRegisterUnavailable};
        TTRegistrationResult(failure);
    }
}

void TTRegistrationResult(const TTRegisterJoinResult& reply)
{
    const int index = reply.index;
    if (!reply.requestId || index < OBJ_STARTUSERINDEX || index >= OBJMAX) return;
    AcquireSRWLockExclusive(&pendingLock);
    const bool matches = pending[index].id == reply.requestId;
    if (matches) pending[index].id = 0;
    ReleaseSRWLockExclusive(&pendingLock);
    if (matches && AtLogin(index)) ClientResult(index, TTRegisterClient, reply.result);
}
