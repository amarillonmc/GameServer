#include "stdafx.h"
#include "Stats.h"
#include "StaticItemOptions.h"
#include "Status.h"
#include "user.h"
#include <limits.h>

namespace StaticItemOptions {
namespace Stats {
namespace {
int AddUpTo(int base, int bonus, int maximum)
{
    if (bonus <= 0 || base >= maximum) return base;
    return static_cast<int>((std::min)(static_cast<__int64>(base) + bonus, static_cast<__int64>(maximum)));
}

int GaugeBonus(double base, int added, int points, int maximum)
{
    // The client receives these maxima as WORDs. Never change the character's saved base.
    const int room = static_cast<int>((std::max)(0.0, maximum - base));
    return AddUpTo((std::min)(added, room), points, room);
}
}

bool AffectsGauges(int index)
{
    return Value(index, 7) || Value(index, 10) || Value(index, 33) || Value(index, 53) ||
        Status::HpReductionPercent(index);
}

void ApplyAttributes(OBJECTSTRUCT* obj)
{
    const int points = Value(obj->m_Index, 33);
    obj->AddStrength  = static_cast<short>(AddUpTo(obj->AddStrength,  points, SHRT_MAX));
    obj->AddDexterity = static_cast<short>(AddUpTo(obj->AddDexterity, points, SHRT_MAX));
    obj->AddVitality  = static_cast<short>(AddUpTo(obj->AddVitality,  points, SHRT_MAX));
    obj->AddEnergy    = static_cast<short>(AddUpTo(obj->AddEnergy,    points, SHRT_MAX));
}

short AddCommand(OBJECTSTRUCT* obj, int wingCommand)
{
    const int points = obj->Class == CLASS_DARKLORD ? Value(obj->m_Index, 33) : 0;
    return static_cast<short>(AddUpTo(wingCommand, points, SHRT_MAX));
}

void ApplyDerived(OBJECTSTRUCT* obj)
{
    const int index = obj->m_Index;
    const bool allStats = Value(index, 33) != 0;
    const int hp = Value(index, 7);
    const int ag = Value(index, 10);
    const int sd = Value(index, 53);
    const int reduction = Status::HpReductionPercent(index);
    if (allStats || hp || reduction)
        obj->AddLife = GaugeBonus(obj->MaxLife, obj->AddLife, hp, MAX_LIFE_VALUE);
    if (allStats)
        obj->AddMana = GaugeBonus(obj->MaxMana, obj->AddMana, 0, MAX_MANA_VALUE);
    if (allStats || ag)
        obj->AddBP = GaugeBonus(obj->MaxBP, obj->AddBP, ag, MAX_BP_VALUE);
    if (allStats || sd)
        obj->iAddShield = GaugeBonus(obj->iMaxShield, obj->iAddShield, sd, MAX_SD_VALUE);

    if (reduction > 0) {
        const int maxLife = static_cast<int>(obj->MaxLife + obj->AddLife);
        const int loss = static_cast<int>(static_cast<__int64>(maxLife) * reduction / 100);
        obj->AddLife -= (std::min)(loss, (std::max)(0, maxLife - 1));
    }

    const int speed = Value(index, 54);
    obj->m_AttackSpeed = AddUpTo(obj->m_AttackSpeed, speed, USHRT_MAX);
    obj->m_MagicSpeed = AddUpTo(obj->m_MagicSpeed, speed, USHRT_MAX);
    if (!obj->m_btDisableExpGain)
        obj->m_wExprienceRate = static_cast<WORD>(AddUpTo(obj->m_wExprienceRate, Value(index, 50), USHRT_MAX));
    obj->m_wItemDropRate = static_cast<WORD>(AddUpTo(obj->m_wItemDropRate, Value(index, 51), USHRT_MAX));
}

int ChaosRate(int index, int baseRate)
{
    const int bonus = Value(index, 49);
    return bonus > 0 ? (std::min)(100, AddUpTo(baseRate, bonus, 100)) : baseRate;
}

void ApplyChaosRate(OBJECTSTRUCT* obj)
{
    obj->ChaosSuccessRate = static_cast<BYTE>(ChaosRate(obj->m_Index, obj->ChaosSuccessRate));
}
}
}
