#pragma once

namespace FakeOnline { struct Config; }

namespace FakeBehavior {
void Tick(int index, const FakeOnline::Config& config);
void Forget(int index);
void OnAttacked(int victim, int attacker);
}
