#pragma once

namespace StaticItemOptions {
bool Load(const char* settingsPath);
void Shutdown();
bool HandleCommand(int index, const char* text);
void Reset(int characterIndex);
void Rebuild(int characterIndex);
void OnBrokenEquipment(int characterIndex, int slot);
bool HasOptions(int characterIndex);
// 0 = unconditional character calculation, 1 = PvM, 2 = PvP.
int Value(int characterIndex, int optionId, int context = 0);
int RollValue(int characterIndex, int optionId, int context = 0);
bool Roll(int characterIndex, int optionId, int context = 0);
}
