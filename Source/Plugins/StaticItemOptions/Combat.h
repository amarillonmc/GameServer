#pragma once

namespace StaticItemOptions
{
	namespace Combat
	{
		// One instance per landed direct attack. A zero context disables equipment effects.
		struct Hit
		{
			int attacker;
			int target;
			int context;
			bool critical;
			bool excellent;
			bool resistCritical;
			bool resistExcellent;
			bool resistDouble;
			bool triple;
			bool wizardMasterDouble;
			bool ignoreDefense;
			bool resistIgnoreDefense;
			bool ignoreSD;
			bool resistIgnoreSD;
		};

		int Context(int attacker, int target);
		Hit Prepare(int attacker, int target, int context);
		int Defense(const Hit& hit, int defense);
		int Damage(const Hit& hit, int damage, bool skill);
		int ComboDamage(const Hit& hit, int damage);
		int Reaction(const Hit& hit, int actualDamage, int& shieldDamage);
		bool InstantKill(const Hit& hit);
		int CurrentLife(int index);
	}
}
