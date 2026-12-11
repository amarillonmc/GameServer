#include "stdafx.h"
#include "PlayerHosting.h"
#include "PlayerHostSession.h"
#include "../FakeOnline/FakeBehavior.h"
#include "../FakeOnline/FakeSession.h"
#include "../GremoryCase/GremoryCase.h"
#include "GameMain.h"
#include "LogProc.h"
#include "giocp.h"
#include "protocol.h"

namespace PlayerHosting {
namespace {
struct Hunt {
    std::string account, character;
    int skill, map;
    bool pick;
};
std::map<int, Hunt> hunts;
volatile LONG haveHunts = 0;
volatile LONG pickItems = 1;

struct Lock {
    Lock() { EnterCriticalSection(&criti); }
    ~Lock() { LeaveCriticalSection(&criti); }
};

bool ParseSkill(const char* arg, int& skill) {
    while (*arg == ' ') ++arg;
    skill = -1;
    if (!*arg) return true;
    if (*arg < '0' || *arg > '9') return false;
    char* end;
    long value = strtol(arg, &end, 10);
    while (*end == ' ') ++end;
    if (*end || value < 0 || value > 65535) return false;
    skill = static_cast<int>(value);
    return true;
}

void Tell(int index, const char* en, const char* zh) {
    LocalizedNotice::FromTranslations(1, en, zh).SendTo(index);
}
}

bool Load(const char* path) {
    const int pick = GetPrivateProfileIntA("PlayerHosting", "PickItem", 1, path);
    if (pick != 0 && pick != 1) return false;
    InterlockedExchange(&pickItems, pick);
    return true;
}

bool HandleCommand(int index, const char* text) {
    constexpr char command[] = "/offattack";
    constexpr size_t length = sizeof(command) - 1;
    if (_strnicmp(text, command, length) || (text[length] && text[length] != ' ')) return false;
    int requested;
    if (!ParseSkill(text + length, requested)) {
        Tell(index, "/offattack [skill number]", u8"用法：/offattack [攻击技能编号]");
        return true;
    }
    Lock lock;
    if (!OBJMAX_RANGE(index) || FakeSession::Held(index) || PlayerHostSession::Active(index)) return true;
    OBJECTSTRUCT& o = gObj[index];
    if (o.Type != OBJ_USER || o.Connected != PLAYER_PLAYING || o.m_socket == INVALID_SOCKET) return true;
    if (!o.Live || o.DieRegen || o.RegenOk || o.Teleport || o.CloseCount >= 0 ||
        o.m_bMapSvrMoveReq || o.m_bMapSvrMoveQuit || o.m_IfState.use || o.pTransaction ||
        o.ChaosLock || o.m_bPShopOpen || o.m_bPShopTransaction || o.m_iDuelUser >= 0 ||
        !o.PlayerExtraInfoReceived || !o.AccountExtraInfoReceived || GremoryCase::IsClaimPending(index)) {
        Tell(index, "Finish the current action before starting offline hunting.",
            u8"请先结束当前操作，再开启托管。");
        return true;
    }
    const int skill = FakeBehavior::SelectStationarySkill(index, requested);
    if (skill < 0) {
        Tell(index, "Choose a supported attack skill you have learned, or use /offattack.",
            u8"请选择已学会且支持的攻击技能，或直接输入 /offattack。");
        return true;
    }
    hunts[index] = {o.AccountID, o.Name, skill, o.MapNumber, pickItems != 0};
    InterlockedExchange(&haveHunts, 1);
    if (!PlayerHostSession::Begin(index)) {
        OnEnded(index);
        Tell(index, "Offline hunting is currently unavailable. Please try again.",
            u8"当前无法开启托管，请稍后重试。");
    }
    return true;
}

void SendExitNotice(int index) {
    // Same response as choosing Exit Game in the S6 client.
    GCCloseMsgSend(index, 0);
}

void OnDetached(int index) {
    Lock lock;
    auto it = hunts.find(index);
    if (it == hunts.end()) return;
    FakeBehavior::Forget(index);
    const Hunt& h = it->second;
    OBJECTSTRUCT& o = gObj[index];
    if (o.PathCount) {
        o.PathCount = o.PathCur = o.PathStartEnd = 0;
        o.TX = o.X;
        o.TY = o.Y;
        gObjSetPosition(index, o.X, o.Y);
    }
    LogAddTD("[PlayerHosting] started character=%s map=%d x=%d y=%d skill=%d exp=%lu",
        h.character.c_str(), o.MapNumber, o.X, o.Y, h.skill, o.Experience);
}

void OnEnded(int index) {
    Lock lock;
    auto it = hunts.find(index);
    if (it == hunts.end()) return;
    FakeBehavior::Forget(index);
    LogAddTD("[PlayerHosting] ended character=%s", it->second.character.c_str());
    hunts.erase(it);
    if (hunts.empty()) InterlockedExchange(&haveHunts, 0);
}

void Tick() {
    PlayerHostSession::Tick();
    if (!haveHunts) return;
    Lock lock;
    for (auto it = hunts.begin(); it != hunts.end();) {
        // Native combat and pickup callbacks may close the current character.
        const auto& entry = *it++;
        const int index = entry.first;
        const Hunt& h = entry.second;
        if (!PlayerHostSession::Ready(index)) continue;
        const OBJECTSTRUCT& o = gObj[index];
        if (h.character == o.Name && h.account == o.AccountID && h.map == o.MapNumber)
            FakeBehavior::TickStationary(index, h.skill, h.pick);
    }
}

void Shutdown() { PlayerHostSession::Shutdown(); }
}
