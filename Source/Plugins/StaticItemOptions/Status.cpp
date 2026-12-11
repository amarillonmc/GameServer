#include "stdafx.h"
#include "Status.h"
#include "StaticItemOptions.h"
#include "user.h"
#include "protocol.h"
#include "ObjCalCharacter.h"
#include "LogProc.h"
#include <climits>
#include <memory>
#include <mutex>
#include <sstream>

namespace StaticItemOptions {
namespace Status {
namespace {
struct Reduction {
    int percent = 0;
    ULONGLONG until = 0;

    bool Set(int amount, ULONGLONG now, ULONGLONG deadline) {
        if (amount <= 0 || (until > now && amount < percent)) return false;
        const bool changed = percent != amount;
        percent = amount;
        until = deadline;
        return changed;
    }

    bool Expire(ULONGLONG now) {
        if (!percent || until > now) return false;
        percent = 0;
        until = 0;
        return true;
    }
};

struct Effects {
    Reduction hp, slow;
    ULONGLONG blindUntil = 0, invulnerableUntil = 0, paralysisReady = 0, lastAction = 0;
    float originalMaxLife = 0, reducedMaxLife = 0;
    int originalDelay = 0, increasedDelay = 0;
    bool appliedFreeze = false, appliedStun = false;
};
Effects effects[OBJMAX];
std::mutex locks[64];
struct Settings {
    int duration = 5, maxPercent = 50, paralysisCooldown = 10;
    bool protectedClasses[MAX_MONSTER_TYPE] = {};
};
std::shared_ptr<const Settings> settings = std::make_shared<Settings>();

std::mutex& LockFor(int index) { return locks[index % 64]; }
ULONGLONG Deadline(ULONGLONG now, int seconds) {
    return now + 1000ULL * (std::min)(3600, seconds);
}

bool Invalid(const char* key) {
    LogAddTD("[StaticItemOptions] settings.ini: invalid %s", key);
    return false;
}

bool ReadSetting(const char* path, const char* key, int& value, int low, int high) {
    char field[64] = {};
    if (GetPrivateProfileStringA("StaticItemOptions", key, std::to_string(value).c_str(),
                                 field, sizeof(field), path) >= sizeof(field) - 1) return Invalid(key);
    std::istringstream input(field);
    std::string extra;
    if (!(input >> value) || (input >> extra) || value < low || value > high) return Invalid(key);
    return true;
}

// Monster attack speed is a delay in milliseconds. Preserve the actual spawned
// instance's values (invasions can override the monster template on spawn).
void ApplyMonster(LPOBJ object, Effects& state, bool hpChanged, bool slowChanged) {
    if (hpChanged) {
        if (state.reducedMaxLife > 0 && object->MaxLife == state.reducedMaxLife)
            object->MaxLife = state.originalMaxLife;
        state.reducedMaxLife = 0;
        if (state.hp.percent > 0) {
            state.originalMaxLife = object->MaxLife;
            state.reducedMaxLife = (std::max)(1.0f, object->MaxLife * (100 - state.hp.percent) / 100.0f);
            object->MaxLife = state.reducedMaxLife;
            object->Life = (std::min)(object->Life, object->MaxLife);
        }
    }
    if (slowChanged) {
        if (state.increasedDelay > 0 && object->m_AttackSpeed == state.increasedDelay)
            object->m_AttackSpeed = state.originalDelay;
        state.increasedDelay = 0;
        if (state.slow.percent > 0 && object->m_AttackSpeed > 0) {
            state.originalDelay = object->m_AttackSpeed;
            state.increasedDelay = static_cast<int>((std::min)(static_cast<long long>(INT_MAX),
                100LL * object->m_AttackSpeed / (100 - state.slow.percent)));
            object->m_AttackSpeed = state.increasedDelay;
        }
    }
}
}

bool Configure(const char* path) {
    auto next = std::make_shared<Settings>();
    if (!ReadSetting(path, "ReduceEffectDuration", next->duration, 1, 3600) ||
        !ReadSetting(path, "ReduceEffectMaxRate", next->maxPercent, 1, 99) ||
        !ReadSetting(path, "ParalysisCooldownSeconds", next->paralysisCooldown, 0, 3600)) return false;
    char text[8192] = {};
    const char* key = "ProtectedMonsterClasses";
    if (GetPrivateProfileStringA("StaticItemOptions", key, "", text, sizeof(text), path) >= sizeof(text) - 1)
        return Invalid(key);
    const std::string list(text);
    if (list.find_first_not_of(" \t") != std::string::npos) {
        std::istringstream input(list);
        std::string token;
        if (list.back() == ',') return Invalid(key);
        while (std::getline(input, token, ',')) {
            std::istringstream number(token);
            int id;
            std::string extra;
            if (!(number >> id) || (number >> extra) || id < 0 || id >= MAX_MONSTER_TYPE) return Invalid(key);
            next->protectedClasses[id] = true;
        }
    }
    std::atomic_store(&settings, std::shared_ptr<const Settings>(next));
    return true;
}

bool CanControlMonster(int index) {
    if (!OBJMAX_RANGE(index)) return false;
    LPOBJ monster = &gObj[index];
    if (monster->Type != OBJ_MONSTER || monster->m_RecallMon >= 0 ||
        monster->m_ImmuneToMagicCount > 0 || monster->m_ImmuneToHarmCount > 0 ||
        monster->m_MonsterSkillElementInfo.CheckImmuneTime()) return false;
    const int id = monster->Class;
    if (id < 0 || id >= MAX_MONSTER_TYPE || std::atomic_load(&settings)->protectedClasses[id]) return false;
    // Blood Castle objectives, Crywolf altars, siege objects and imperial gates.
    if ((id >= 131 && id <= 134) || (id >= 204 && id <= 209) ||
        (id >= 215 && id <= 219) || (id >= 524 && id <= 528)) return false;
    switch (id) {
    case 200: case 277: case 278: case 283: case 285: case 288:
    case 275: case 309: case 338: case 340: case 349: case 361: case 362: case 363:
    case 364: case 440: case 459: case 561:
        return false;
    default:
        return true;
    }
}

bool Reset(int index) {
    if (!OBJMAX_RANGE(index)) return false;
    std::lock_guard<std::mutex> guard(LockFor(index));
    Effects& state = effects[index];
    LPOBJ object = &gObj[index];
    const bool recalculate = state.hp.percent > 0 && object->Type == OBJ_USER;
    if (object->Type == OBJ_MONSTER) {
        state.hp.percent = state.slow.percent = 0;
        ApplyMonster(object, state, state.reducedMaxLife > 0, state.increasedDelay > 0);
        if (state.appliedFreeze) {
            object->m_SkillHarden = object->m_SkillHardenTime = 0;
            object->m_ViewSkillState &= ~0x20;
        }
        if (state.appliedStun) {
            object->m_iSkillStunTime = 0;
            object->m_ViewSkillState &= ~0x1000;
        }
    }
    state = Effects();
    return recalculate;
}

void Update(int index) {
    if (!OBJMAX_RANGE(index)) return;
    LPOBJ object = &gObj[index];
    const ULONGLONG now = GetTickCount64();
    {
        std::lock_guard<std::mutex> guard(LockFor(index));
        Effects& state = effects[index];
        if (!object->m_SkillHardenTime) state.appliedFreeze = false;
        if (!object->m_iSkillStunTime) state.appliedStun = false;
        const bool hp = state.hp.Expire(now);
        const bool slow = state.slow.Expire(now);
        if (!hp && !slow) return;
        if (slow) state.lastAction = 0;
        if (object->Type == OBJ_MONSTER) ApplyMonster(object, state, hp, slow);
        if (!hp) return;
    }
    if (object->Type == OBJ_USER && object->Live && !object->DieRegen)
        gObjCalCharacter(index);
}

int HpReductionPercent(int index) {
    if (!OBJMAX_RANGE(index)) return 0;
    std::lock_guard<std::mutex> guard(LockFor(index));
    return effects[index].hp.percent;
}

bool AllowPlayerAction(int index) {
    if (!OBJMAX_RANGE(index) || gObj[index].Type != OBJ_USER) return true;
    std::lock_guard<std::mutex> guard(LockFor(index));
    Effects& state = effects[index];
    if (!state.slow.percent) return true;
    const ULONGLONG now = GetTickCount64();
    if (state.slow.until <= now) return true;
    const int normalInterval = (std::max)(1, gObj[index].m_DetectSpeedHackTime);
    const ULONGLONG interval = 100ULL * normalInterval / (100 - state.slow.percent);
    if (state.lastAction && now - state.lastAction < interval) return false;
    state.lastAction = now;
    return true;
}

bool ResistStun(int index, int context) {
    const int percent = Value(index, 39, context);
    return percent >= 100 || (percent > 0 && rand() % 100 < percent);
}

bool IsInvulnerable(int index, int context) {
    if (!OBJMAX_RANGE(index) || gObj[index].Type != OBJ_USER) return false;
    if (Value(index, 48, context) > 0) return true;
    std::lock_guard<std::mutex> guard(LockFor(index));
    return effects[index].invulnerableUntil > GetTickCount64();
}

bool BlocksDamageFrom(int target, int source) {
    if (!OBJMAX_RANGE(target) || gObj[target].Type != OBJ_USER) return false;
    int context = 1;
    if (OBJMAX_RANGE(source)) {
        const auto& from = gObj[source];
        const int owner = from.m_RecallMon;
        if (from.Type == OBJ_USER || (from.Type == OBJ_MONSTER && OBJMAX_RANGE(owner) && gObj[owner].Type == OBJ_USER))
            context = 2;
    }
    return IsInvulnerable(target, context);
}

bool PreventHit(int attacker, int target, int context) {
    if (IsInvulnerable(target, context)) return true;
    if (!OBJMAX_RANGE(attacker)) return false;
    std::lock_guard<std::mutex> guard(LockFor(attacker));
    return effects[attacker].blindUntil > GetTickCount64();
}

void OnDirectHit(int attacker, int target, int context) {
    if (!OBJMAX_RANGE(attacker) || !OBJMAX_RANGE(target) || attacker == target) return;
    LPOBJ source = &gObj[attacker], victim = &gObj[target];
    if (!victim->Live || victim->DieRegen || victim->Life <= 0 ||
        (source->Type != OBJ_USER && source->Type != OBJ_MONSTER)) return;
    const ULONGLONG now = GetTickCount64();
    if (victim->Type == OBJ_USER) {
        {
            std::lock_guard<std::mutex> guard(LockFor(target));
            if (effects[target].invulnerableUntil <= now) {
                const int seconds = RollValue(target, 31, context);
                if (seconds > 0) effects[target].invulnerableUntil = Deadline(now, seconds);
            }
        }
        if (context == 2 && victim->m_iSkillInvisibleTime <= 0 && Roll(target, 16, context)) {
            victim->m_iSkillInvisibleTime = 3;
            victim->m_ViewSkillState |= 0x4000;
            GCSkillInfoSend(victim, 1, 0x12);
        }
    } else if (!CanControlMonster(target)) {
        return;
    }
    if (source->Type != OBJ_USER) return;

    const auto config = std::atomic_load(&settings);
    const int hp = (std::min)(config->maxPercent, RollValue(attacker, 0, context));
    const int slow = (std::min)(config->maxPercent, RollValue(attacker, 1, context));
    const int blind = RollValue(attacker, 32, context);
    const bool freeze = victim->m_SkillHardenTime <= 0 && Roll(attacker, 2, context) &&
        !retResistance(victim, R_ICE);
    bool recalculate = false, stun = false;
    {
        std::lock_guard<std::mutex> guard(LockFor(target));
        Effects& state = effects[target];
        const ULONGLONG until = Deadline(now, config->duration);
        const bool hpChanged = state.hp.Set(hp, now, until);
        const bool slowChanged = state.slow.Set(slow, now, until);
        if (victim->Type == OBJ_MONSTER)
            ApplyMonster(victim, state, hpChanged, slowChanged);
        else
            recalculate = hpChanged;
        if (blind > 0) state.blindUntil = (std::max)(state.blindUntil, Deadline(now, blind));
        if (freeze) {
            victim->m_SkillHarden = victim->m_SkillHardenTime = 5;
            victim->m_ViewSkillState |= 0x20;
            victim->PathCount = victim->PathStartEnd = 0;
            state.appliedFreeze = true;
        }
        if (victim->m_iSkillStunTime <= 0) {
            const int paralysis = state.paralysisReady <= now ? RollValue(attacker, 36, context) : 0;
            const int seconds = Roll(attacker, 3, context) ? (std::max)(3, paralysis) : paralysis;
            if (seconds > 0 && !ResistStun(target, context)) {
                victim->m_iSkillStunTime = (std::min)(3600, seconds);
                victim->m_ViewSkillState |= 0x1000;
                state.appliedStun = true;
                stun = true;
                if (paralysis > 0) state.paralysisReady = Deadline(now, config->paralysisCooldown);
            }
        }
    }
    if (freeze) GCSkillInfoSend(victim, 1, 0x39);
    if (stun) GCSkillInfoSend(victim, 1, 0x3D);
    if (freeze || stun) gObjSetPosition(target, victim->X, victim->Y);
    if (recalculate) gObjCalCharacter(target);
}
}
}
