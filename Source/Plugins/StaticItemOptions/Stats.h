#pragma once

struct OBJECTSTRUCT;

namespace StaticItemOptions {
namespace Stats {
bool AffectsGauges(int index);
void ApplyAttributes(OBJECTSTRUCT* obj);
short AddCommand(OBJECTSTRUCT* obj, int wingCommand);
void ApplyDerived(OBJECTSTRUCT* obj);
int ChaosRate(int index, int baseRate);
void ApplyChaosRate(OBJECTSTRUCT* obj);
}
}
