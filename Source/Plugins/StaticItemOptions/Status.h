#pragma once

namespace StaticItemOptions {
namespace Status {
bool Configure(const char* iniPath);
bool Reset(int index);
void Update(int index);
int HpReductionPercent(int index);
bool CanControlMonster(int index);
bool AllowPlayerAction(int index);
bool ResistStun(int index, int context);
bool IsInvulnerable(int index, int context);
bool BlocksDamageFrom(int target, int source);
bool PreventHit(int attacker, int target, int context);
void OnDirectHit(int attacker, int target, int context);
}
}
