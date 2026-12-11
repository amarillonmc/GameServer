#pragma once

namespace FakeOnline { struct Config; }

namespace FakeBehavior {
void Tick(int index, const FakeOnline::Config& config);
void Forget(int index);
void OnAttacked(int victim, int attacker);
// A stationary player's actions use the same skill and loot rules as the roster.
// requested < 0 selects a learned attack, 0 means normal weapon attacks.
int SelectStationarySkill(int index, int requested);
void TickStationary(int index, int skill, bool pickItem);
}
