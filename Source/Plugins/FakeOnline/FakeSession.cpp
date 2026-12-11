#include "stdafx.h"
#include "Plugins/PlayerHosting/PlayerHostSession.h"
#include "FakeSession.h"
#include "FakeOnline.h"
#include "GameMain.h"
#include "protocol.h"
#include "DSProtocol.h"
#include "SProtocol.h"
#include "SCFExDBProtocol.h"
#include "DBSockMng.h"
#include "../common/winutil.h"

namespace {
enum Phase {
    Free, Starting, WaitingForLogin, Authenticated, WaitingForCharacter,
    ApplyingCharacter, WaitingForExtras, Playing, DrainingLogin, DrainingCharacter
};
struct Session {
    volatile LONG phase;
    volatile LONG nativeLogin, nativeCharacter;
    DWORD started;
    char account[11], character[11];
    bool stopping;
    int dataLine;
    SOCKET dataSocket;
};
Session sessions[OBJMAXUSER] = {};
volatile LONG heldCount = 0;

struct Lock {
    Lock() { EnterCriticalSection(&criti); }
    ~Lock() { LeaveCriticalSection(&criti); }
};
Session* Find(int index) {
    return index >= OBJ_STARTUSERINDEX && index < OBJMAX ? &sessions[index-OBJ_STARTUSERINDEX] : NULL;
}
void SetPhase(Session& s, Phase phase) {
    InterlockedExchange(&s.phase, phase);
}
void Release(Session& s) {
    SetPhase(s, Free);
    InterlockedDecrement(&heldCount);
}
bool ValidField(const char* text) {
    return text && text[0] && strlen(text) <= MAX_ACCOUNT_LEN;
}
bool DataAvailable() {
    const int line = cDBSMng.m_ActiveServer;
    return line >= 0 && line < 2 &&
        (cDBSMng.wsCDBS[line].GetConnect() || cDBSMng.wsCDBS[1-line].GetConnect());
}
bool PendingLinkGone(const Session& s) {
    if (s.phase == DrainingLogin)
        return wsJServerCli.GetConnect() == FALSE;
    // The standard send selects its final line after failover. A disconnected
    // transport cannot deliver a pending reply after its slot is released.
    return s.dataLine < 0 || s.dataLine > 1 || s.dataSocket == INVALID_SOCKET ||
        cDBSMng.wsCDBS[s.dataLine].GetSocket() != s.dataSocket || !cDBSMng.wsCDBS[s.dataLine].GetConnect();
}
}

bool FakeSession::Held(int index) {
    const Session* s = Find(index);
    return s && s->phase != Free;
}
// JS/DS replies identify a player by slot and names. A real socket may close
// before its answer arrives, including an answer for this exact same account.
// Keep that slot out of the managed allocator until the native requests finish.
void FakeSession::NativeRequestStarted(int index, NativeRequest kind) {
    Session* s = Find(index);
    if (!s || Held(index)) return;
    InterlockedIncrement(kind == NativeRequest::Login ? &s->nativeLogin : &s->nativeCharacter);
}
void FakeSession::NativeRequestFinished(int index, NativeRequest kind) {
    Session* s = Find(index);
    if (!s || Held(index)) return;
    volatile LONG* counter = kind == NativeRequest::Login ? &s->nativeLogin : &s->nativeCharacter;
    LONG count = InterlockedCompareExchange(counter, 0, 0);
    while (count > 0) {
        const LONG observed = InterlockedCompareExchange(counter, count - 1, count);
        if (observed == count) break;
        count = observed;
    }
}
bool FakeSession::Active(int index) {
    const Session* s = Find(index);
    return s && s->phase > Free && s->phase < DrainingLogin;
}
bool FakeSession::Loading(int index) {
    const Session* s = Find(index);
    return s && s->phase > Free && s->phase < Playing;
}
bool FakeSession::Ready(int index) {
    const Session* s = Find(index);
    return s && s->phase == Playing && !s->stopping && gObj[index].Connected == PLAYER_PLAYING;
}
int FakeSession::Begin(const char* account, const char* password, const char* character) {
    if (!ValidField(account) || !ValidField(password) || !ValidField(character)) return -1;
    Lock lock;
    if (gDisconnect || !JoinServerConnected || !wsJServerCli.GetConnect() || !DataAvailable()) return -1;
    int occupied = 0, index = -1;
    // High slots avoid churning the low slots used by ordinary fresh connections.
    for (int i = OBJMAX-1; i >= OBJ_STARTUSERINDEX; --i) {
        if (Held(i) && !_stricmp(Find(i)->account, account)) return -1;
        if (gObj[i].Connected != PLAYER_EMPTY) {
            ++occupied;
            if (!_stricmp(gObj[i].AccountID, account)) return -1;
        } else if (index < 0 && !Held(i) && !PlayerHostSession::HoldSlot(i) && !Find(i)->nativeLogin && !Find(i)->nativeCharacter &&
                   gObj[i].PerSocketContext->dwIOCount == 0) {
            index = i;
        }
    }
    if (index < 0 || occupied >= gServerMaxUser) return -1;
    Session& s = *Find(index);
    strcpy_s(s.account, account);
    strcpy_s(s.character, character);
    s.stopping = false;
    s.started = GetTickCount();
    SetPhase(s, Starting);
    InterlockedIncrement(&heldCount);
    char localIp[] = "127.0.0.1";
    if (gObjAdd(INVALID_SOCKET, localIp, index) < 0) {
        Release(s);
        return -1;
    }

    PMSG_IDPASS login = {};
    memcpy(login.CliVersion, szClientVersion, sizeof(login.CliVersion));
    memcpy(login.CliSerial, szGameServerExeSerial, sizeof(login.CliSerial));
    memcpy(login.Id, account, strlen(account));
    memcpy(login.Pass, password, strlen(password));
    BuxConvert(login.Id, sizeof(login.Id));
    BuxConvert(login.Pass, sizeof(login.Pass));
    login.TickCount = s.started;
    gObj[index].m_PacketCheckTime = s.started - 300;
    CSPJoinIdPassRequest(&login, index);
    SecureZeroMemory(&login, sizeof(login));
    if (!gObj[index].LoginMsgSnd || s.stopping) {
        Stop(index);
        return -1;
    }
    SetPhase(s, WaitingForLogin);
    return index;
}
void FakeSession::RequestStop(int index) {
    if (Active(index)) {
        Lock lock;
        if (Active(index)) Find(index)->stopping = true;
    }
}
void FakeSession::Stop(int index) {
    if (!Active(index)) return;
    Lock lock;
    if (!Active(index)) return;
    // gObjDel runs the same saves, viewport removal and JS logout used on a socket close.
    gObjDel(index);
}
void FakeSession::Removed(int index) {
    if (!Active(index)) return;
    Session& s = *Find(index);
    if (s.phase == WaitingForLogin) SetPhase(s, DrainingLogin);
    else if (s.phase == WaitingForCharacter) SetPhase(s, DrainingCharacter);
    else Release(s);
}
bool FakeSession::FilterLogin(int index, char* account, int result, int dbNumber, int userNumber) {
    if (!Held(index)) {
        NativeRequestFinished(index, NativeRequest::Login);
        return false;
    }
    Lock lock;
    Session& s = *Find(index);
    if (strcmp(s.account, account) != 0) {
        // A previously disconnected socket may still have had a JS login pending.
        // Release that successful registration without touching the current slot.
        if (result == 1 || result == 15) GJPAccountFail(index, account, dbNumber, userNumber);
        return true;
    }
    if (s.phase != WaitingForLogin && s.phase != DrainingLogin) return true;
    if (s.phase == WaitingForLogin) return false;
    // JS may have committed the login while an operator was cancelling the batch.
    if (result == 1 || result == 15) GJPAccountFail(index, account, dbNumber, userNumber);
    Release(s);
    return true;
}
void FakeSession::AfterLogin(int index, int result) {
    if (!Active(index)) return;
    Lock lock;
    Session& s = *Find(index);
    if (s.phase != WaitingForLogin) return;
    SetPhase(s, Authenticated);
    if (result != 1 || gObj[index].Connected != PLAYER_LOGGED) {
        FakeOnline::Log("Login refused for %s (result %d).", s.character, result);
        Stop(index);
        return;
    }
    GDGetAccounExtraInfo(index, gObj[index].AccountID);
}
bool FakeSession::FilterCharacter(int index, const char* account, const char* character) {
    if (!Held(index)) {
        NativeRequestFinished(index, NativeRequest::Character);
        return false;
    }
    Lock lock;
    Session& s = *Find(index);
    if (strncmp(s.account, account, 10) != 0 || strncmp(s.character, character, 10) != 0) return true;
    if (s.phase == DrainingCharacter) {
        Release(s);
        return true;
    }
    if (s.phase != WaitingForCharacter) return true;
    SetPhase(s, ApplyingCharacter);
    return false;
}
void FakeSession::CharacterLoaded(int index) {
    if (Active(index) && Find(index)->phase == ApplyingCharacter)
        SetPhase(*Find(index), WaitingForExtras);
}
void FakeSession::Tick() {
    if (heldCount == 0) return;
    Lock lock;
    const DWORD now = GetTickCount();
    for (int index = OBJ_STARTUSERINDEX; index < OBJMAX; ++index) {
        Session& s = *Find(index);
        if (s.phase == Free) continue;
        if (s.phase == DrainingLogin || s.phase == DrainingCharacter) {
            if (PendingLinkGone(s)) Release(s);
            continue;
        }
        if (s.stopping || (s.phase != Playing && now-s.started >= 30000)) {
            FakeOnline::Log("Closing %s during session stage %ld.", s.character, s.phase);
            Stop(index);
            continue;
        }
        if (s.phase == Authenticated && gObj[index].AccountExtraInfoReceived &&
            now-gObj[index].m_PacketCheckTime >= 300 && DataAvailable()) {
            PMSG_CHARMAPJOIN request = {};
            memcpy(request.Name, s.character, strlen(s.character));
            SetPhase(s, WaitingForCharacter);
            CGPCharacterMapJoinRequest(&request, index);
            s.dataLine = cDBSMng.m_ActiveServer;
            s.dataSocket = s.dataLine >= 0 && s.dataLine < 2 ? cDBSMng.wsCDBS[s.dataLine].GetSocket() : INVALID_SOCKET;
        }
        if (s.phase == WaitingForExtras && gObj[index].PlayerExtraInfoReceived &&
            (!ReadConfig.S6E2 || !gObjIsNewClass(&gObj[index]) || gObj[index].PlayerSkillTreeInfoReceived) &&
            gObj[index].Connected == PLAYER_PLAYING) {
            SetPhase(s, Playing);
            FakeOnline::Log("%s entered the world.", s.character);
        }
        if (s.phase == Playing && gObj[index].RegenOk == 1)
            gObjMoveDataLoadingOK(index);
    }
}
