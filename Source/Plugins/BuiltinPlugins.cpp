#include "stdafx.h"
#include "BuiltinPlugins.h"
#include "StaticItemOptions/StaticItemOptions.h"
#include "PlayerHosting/PlayerHosting.h"
#include "FakeOnline/FakeOnline.h"
#include "PartyReconnect/PartyReconnect.h"
#include "GremoryCase/GremoryCase.h"
#include "EventCalendar/EventCalendar.h"
#include "PandoraMining/PandoraMining.h"
#include "PandoraMining/MiningRewards.h"
#include "LogProc.h"
#include "user.h"

namespace BuiltinPlugins {
namespace {
struct Module {
    Id id;
    const char* key;
    bool (*load)(const char*);
    bool (*command)(int, const char*);
    void (*tick)();
};
const Module modules[] = {
    {PartyReconnectId, "PartyReconnect", PartyReconnect::Load, nullptr, PartyReconnect::Expire},
    {GremoryCaseId, "GremoryCase", GremoryCase::Load, GremoryCase::HandleCommand, GremoryCase::Tick},
    {EventCalendarId, "EventCalendar", EventCalendar::Load, EventCalendar::HandleCommand, nullptr},
    {PandoraMiningId, "PandoraMining", PandoraMining::Load, nullptr, nullptr},
    {FakeOnlineId, "FakeOnline", FakeOnline::Load, nullptr, nullptr},
    {PlayerHostingId, "PlayerHosting", PlayerHosting::Load, PlayerHosting::HandleCommand, nullptr},
    {StaticItemOptionsId, "StaticItemOptions", StaticItemOptions::Load, StaticItemOptions::HandleCommand, nullptr}
};
bool enabled[Count] = {};
}

void Initialize(const char* commonIni) {
    PandoraMining::Shutdown();
    for (const Module& module : modules) {
        if (!GetPrivateProfileIntA("Plugins", module.key, (module.id == FakeOnlineId || module.id == PlayerHostingId) ? 0 : 1, commonIni)) {
            if (module.id == StaticItemOptionsId) StaticItemOptions::Shutdown();
            if (module.id == FakeOnlineId) FakeOnline::Disconnect();
            if (module.id == PlayerHostingId && enabled[module.id]) PlayerHosting::Shutdown();
            enabled[module.id] = false;
            LogAddTD("[Plugins] %s disabled", module.key);
            continue;
        }
        char path[MAX_PATH];
        sprintf_s(path, "..\\data\\Plugins\\%s\\settings.ini", module.key);
        const DWORD attrs = GetFileAttributesA(path);
        enabled[module.id] = attrs != INVALID_FILE_ATTRIBUTES &&
            !(attrs & FILE_ATTRIBUTE_DIRECTORY) && module.load(path);
        if (module.id == FakeOnlineId && !enabled[module.id]) FakeOnline::Disconnect();
        if (module.id == StaticItemOptionsId && !enabled[module.id]) StaticItemOptions::Shutdown();
        if (module.id == PlayerHostingId && !enabled[module.id]) PlayerHosting::Shutdown();
        LogAddTD("[Plugins] %s %s (%s)", module.key, enabled[module.id] ? "enabled" : "configuration failed", path);
    }
}

bool IsEnabled(Id id) {
    return id >= 0 && id < Count && enabled[id];
}

bool HandleCommand(int index, const char* text) {
    if (!OBJMAX_RANGE(index) || gObj[index].Type != OBJ_USER || gObj[index].Connected != PLAYER_PLAYING)
        return false;
    for (const Module& module : modules)
        if (enabled[module.id] && module.command && module.command(index, text))
            return true;
    return false;
}

void Tick() {
    // The original Reward Bot shares this delivery service even with its optional UI disabled.
    GremoryCase::TickClaims();
    MiningRewards::Tick();
    PandoraMining::Tick();
    PlayerHosting::Tick();
    FakeOnline::Tick(); // Also drain requests cancelled by a configuration reload.
    for (const Module& module : modules)
        if (enabled[module.id] && module.tick) module.tick();
}
}
