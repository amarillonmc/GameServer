#include "stdafx.h"
#include "FakeOnline.h"
#include "FakeConfig.h"
#include "FakeSession.h"
#include "FakeBehavior.h"
#include "../BuiltinPlugins.h"
#include "giocp.h"
#include "GameMain.h"
#include "MapServerManager.h"
#include "Gate.h"
#include "protocol.h"
#include "ChildWindows.h"
#include "ChildLog.h"
#include "LogProc.h"
#include "MDI.h"

namespace FakeOnline {
namespace {
struct Binding {
    std::string account;
    std::string character;
    bool entered = false;
    bool restart = false;
};
Roster roster;
std::map<int, Binding> sessions;
std::string settingsPath;
volatile LONG ioReady = 0;
CHILDLOG activity;
cChildWindow window;
bool logOpen = false;

struct ObjectLock {
    ObjectLock() { EnterCriticalSection(&criti); }
    ~ObjectLock() { LeaveCriticalSection(&criti); }
};

bool IoStarted() { return InterlockedCompareExchange(&ioReady, 0, 0) != 0; }

bool Matches(const Binding& binding, const Config& cfg) {
    return binding.account == AccountKey(cfg.account) && binding.character == cfg.character;
}

void Start(const Config& cfg) {
    short x, y, level;
    BYTE map, dir;
    if (gGateC.GetGate(cfg.gate, x, y, map, dir, level) < 0 ||
        !g_MapServerManager.CheckMapCanMove(map)) {
        Log("%s: gate %d is unavailable on this GS", cfg.character.c_str(), cfg.gate);
        return;
    }
    const int index = FakeSession::Begin(cfg.account.c_str(), cfg.password.c_str(), cfg.character.c_str());
    if (index < 0) {
        Log("%s: login could not start", cfg.character.c_str());
        return;
    }
    FakeBehavior::Forget(index);
    Binding binding;
    binding.account = AccountKey(cfg.account);
    binding.character = cfg.character;
    sessions[index] = binding;
    Log("%s: login requested", cfg.character.c_str());
}

void Apply(Roster& next) {
    for (auto& item : sessions) {
        auto found = next.accounts.find(item.second.account);
        if (next.serverCode != gGameServerCode || found == next.accounts.end() ||
            !Matches(item.second, found->second)) {
            item.second.restart = false;
            FakeSession::Stop(item.first);
        } else {
            FakeBehavior::Forget(item.first);
        }
    }
    std::swap(roster, next);
}

LRESULT CALLBACK LogProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    switch (message) {
    case WM_TIMER:
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        activity.LogTextPaint(hwnd);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        window.hwnd = NULL;
        return 0;
    }
    return DefWindowProc(hwnd, message, w, l);
}
}

void IoReady() { InterlockedExchange(&ioReady, 1); }

void Log(const char* format, ...) {
    char line[230];
    va_list args;
    va_start(args, format);
    _vsnprintf_s(line, sizeof(line), _TRUNCATE, format, args);
    va_end(args);
    LogAddTD("[FakeOnline] %s", line);
    if (logOpen) {
        activity.LogDateChange();
        activity.LogAddTD("%s", line);
        activity.Flush();
    }
}

bool Load(const char* path) {
    if (!logOpen) {
        activity.LogInit(TRUE, "FAKE_ONLINE_LOG");
        logOpen = true;
    }
    settingsPath = path;
    Reload();
    // Keep the admin menu available to correct a bad file on first load.
    return true;
}

void Reload() {
    if (settingsPath.empty()) return;
    Roster next;
    if (!ReadRoster(settingsPath.c_str(), next)) {
        Log("Reload rejected; prior configuration retained");
        return;
    }
    const size_t count = next.accounts.size();
    if (IoStarted()) {
        ObjectLock lock;
        Apply(next);
    } else std::swap(roster, next);
    Log("Loaded %u account(s) for server %d", static_cast<unsigned>(count), roster.serverCode);
}

void Connect() {
    if (!IoStarted() || !BuiltinPlugins::IsEnabled(BuiltinPlugins::FakeOnlineId)) return;
    ObjectLock lock;
    if (roster.serverCode != gGameServerCode) {
        Log("Configured server %d, this server %d", roster.serverCode, gGameServerCode);
        return;
    }
    for (const auto& entry : roster.accounts) {
        bool active = false;
        for (const auto& owned : sessions)
            if (owned.second.account == entry.first && FakeSession::Active(owned.first)) {
                active = true;
                break;
            }
        if (!active) Start(entry.second);
    }
}

void Disconnect() {
    if (!IoStarted()) return;
    ObjectLock lock;
    for (auto& entry : sessions) {
        entry.second.restart = false;
        FakeSession::Stop(entry.first);
    }
}

void ShowLog() {
    if (!logOpen) return;
    if (window.hwnd) {
        ShowWindow(window.hwnd, SW_RESTORE);
        SetForegroundWindow(window.hwnd);
    } else window.Init("TTFakeOnlineLog", "FAKE ONLINE LOG", mdi.hInstance, LogProc);
}

const Config* ForPlayer(int index) {
    if (!FakeSession::Ready(index)) return nullptr;
    auto it = sessions.find(index);
    if (it == sessions.end() || it->second.restart) return nullptr;
    auto cfg = roster.accounts.find(it->second.account);
    if (cfg == roster.accounts.end() || !Matches(it->second, cfg->second) ||
        _stricmp(gObj[index].AccountID, cfg->second.account.c_str()) ||
        strcmp(gObj[index].Name, cfg->second.character.c_str())) return nullptr;
    return &cfg->second;
}

bool IsPlaying(int index) { return ForPlayer(index) != nullptr; }

void OnDeath(int victim, int killer) {
    if (!FakeSession::Active(victim) || !OBJMAX_RANGE(killer) ||
        gObj[killer].Type != OBJ_USER || killer == victim) return;
    ObjectLock lock;
    const Config* cfg = ForPlayer(victim);
    if (cfg && cfg->deathMessage && !roster.messages.empty()) {
        char line[MAX_CHAT_LEN];
        strcpy_s(line, roster.messages[rand() % roster.messages.size()].c_str());
        ChatSend(&gObj[victim], line);
    }
}

void RestartAfterReset(int index) {
    auto it = sessions.find(index);
    if (it != sessions.end() && IsPlaying(index)) it->second.restart = true;
}

void Tick() {
    if (!IoStarted()) return;
    FakeSession::Tick();
    if (sessions.empty()) return;
    ObjectLock lock;
    std::vector<std::string> resume;
    for (auto it = sessions.begin(); it != sessions.end();) {
        const int index = it->first;
        Binding& binding = it->second;
        if (!FakeSession::Active(index)) {
            FakeBehavior::Forget(index);
            Log("%s: session closed", binding.character.c_str());
            if (binding.restart) resume.push_back(binding.account);
            it = sessions.erase(it);
            continue;
        }
        const Config* cfg = ForPlayer(index);
        if (cfg) {
            if (!binding.entered) {
                Log("%s: in world, level %d, map %d (%d,%d)", cfg->character.c_str(),
                    gObj[index].Level, gObj[index].MapNumber, gObj[index].X, gObj[index].Y);
                binding.entered = true;
            }
            FakeBehavior::Tick(index, *cfg);
        }
        if (binding.restart) FakeSession::Stop(index);
        ++it;
    }
    for (const std::string& key : resume) {
        auto cfg = roster.accounts.find(key);
        if (cfg != roster.accounts.end()) Start(cfg->second);
    }
}
}
