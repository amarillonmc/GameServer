#include "stdafx.h"
#include "Combat.h"
#include "StaticItemOptions.h"
#include "Status.h"
#include "../../ObjAttack.h"
#include <limits.h>
#include <math.h>

namespace StaticItemOptions
{
	namespace Combat
	{
		namespace
		{
			// Reserve room for the native combo and double-damage additions.
			int Bounded(__int64 value)
			{
				if (value <= 0) return 0;
				if (value > INT_MAX / 4) return INT_MAX / 4;
				return static_cast<int>(value);
			}

			int Percent(int amount, int percent)
			{
				return Bounded(static_cast<__int64>(amount) * percent / 100);
			}

			int Reduce(int amount, int percent)
			{
				if (percent <= 0) return amount;
				if (percent >= 100) return 0;
				return amount - Percent(amount, percent);
			}
		}

		int Context(int attacker, int target)
		{
			if (!OBJMAX_RANGE(attacker) || !OBJMAX_RANGE(target) || attacker == target) return 0;
			const int from = gObj[attacker].Type, to = gObj[target].Type;
			if (from == OBJ_USER && to == OBJ_USER) return 2;
			if ((from == OBJ_USER && to == OBJ_MONSTER && gObj[target].m_RecallMon < 0) ||
			    (to == OBJ_USER && from == OBJ_MONSTER && gObj[attacker].m_RecallMon < 0)) return 1;
			return 0;
		}

		Hit Prepare(int attacker, int target, int context)
		{
			Hit hit = {};
			hit.attacker = attacker;
			hit.target = target;
			hit.context = context;
			if (!context) return hit;
			hit.critical = Roll(attacker, 27, context);
			hit.excellent = Roll(attacker, 26, context);
			hit.resistCritical = Roll(target, 21, context);
			hit.resistExcellent = Roll(target, 20, context);
			hit.resistDouble = Roll(target, 22, context);
			hit.triple = Roll(attacker, 29, context) && !Roll(target, 30, context);
			hit.ignoreDefense = Roll(attacker, 28, context);
			hit.resistIgnoreDefense = Roll(target, 23, context);
			if (context == 2)
			{
				hit.ignoreSD = Roll(attacker, 34, context);
				const int resist = Value(target, 38, context);
				hit.resistIgnoreSD = resist >= 100 || (resist > 0 && rand() % 100 < resist);
			}
			return hit;
		}

		int Defense(const Hit& hit, int defense)
		{
			const int bonus = RollValue(hit.target, 8, hit.context);
			return bonus ? Bounded(static_cast<__int64>(defense) + bonus) : defense;
		}

		int Damage(const Hit& hit, int damage, bool skill)
		{
			if (!hit.context || damage <= 0) return damage;
			__int64 bonus = RollValue(hit.attacker, 6, hit.context);
			if (skill) bonus += Value(hit.attacker, 35, hit.context);
			if (hit.context == 1) bonus += Value(hit.attacker, 56, hit.context);
			if (bonus) damage = Bounded(damage + bonus);
			if (hit.triple)
			{
				damage = Bounded(static_cast<__int64>(damage) * 3);
				damage = Bounded(static_cast<__int64>(damage) + Percent(damage, Value(hit.attacker, 41, hit.context)));
			}
			damage = Reduce(damage, RollValue(hit.target, 9, hit.context));
			if (hit.context == 2) damage = Reduce(damage, RollValue(hit.target, 25, hit.context));
			return damage;
		}

		int ComboDamage(const Hit& hit, int damage)
		{
			if (!hit.context) return damage;
			const int increase = RollValue(hit.attacker, 24, hit.context);
			if (increase) damage = Bounded(static_cast<__int64>(damage) + Percent(damage, increase));
			return Reduce(damage, Value(hit.target, 40, hit.context));
		}

		int CurrentLife(int index)
		{
			const double life = ceil(static_cast<double>(gObj[index].Life));
			if (life <= 0) return 0;
			if (life >= INT_MAX) return INT_MAX;
			return static_cast<int>(life);
		}

		bool InstantKill(const Hit& hit)
		{
			if (hit.context == 2) return Roll(hit.attacker, 12, 2);
			return hit.context == 1 && gObj[hit.target].Type == OBJ_MONSTER &&
				Roll(hit.attacker, 11, 1) && Status::CanControlMonster(hit.target);
		}

		// Calculate one retaliation from actual HP + SD lost. The caller commits it
		// directly, so a rebound cannot start another attack, combo or rebound.
		int Reaction(const Hit& hit, int actualDamage, int& shieldDamage)
		{
			shieldDamage = 0;
			if (!hit.context || actualDamage <= 0 || gObj[hit.target].Type != OBJ_USER) return 0;
			int returned = Percent(actualDamage, RollValue(hit.target, 13, hit.context));
			if (hit.context == 2 && Roll(hit.target, 19, 2) && returned < actualDamage)
				returned = actualDamage;
			int hpOnly = 0;
			if (hit.context == 2)
			{
				if (Roll(hit.target, 17, 2)) hpOnly = CurrentLife(hit.attacker);
				else if (Roll(hit.target, 18, 2)) hpOnly = CurrentLife(hit.attacker) / 10;
			}
			if ((!returned && !hpOnly) || Status::IsInvulnerable(hit.attacker, hit.context)) return 0;
			if (hit.context == 2 && returned)
				shieldDamage = gclassObjAttack.GetShieldDamage(&gObj[hit.target], &gObj[hit.attacker], returned);
			const __int64 projected = static_cast<__int64>(returned) - shieldDamage + hpOnly;
			const int life = CurrentLife(hit.attacker);
			return projected > life ? life : static_cast<int>(projected);
		}
	}
}
