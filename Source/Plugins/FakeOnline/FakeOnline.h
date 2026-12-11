#pragma once
#include <string>

namespace FakeOnline {
struct Config {
    std::string account, password, character;
    int skill, buffs[3], resetAuto, gate, x, y, attackRange, moveRange, returnMinutes;
    int pickItem, pvpMode, partyMode, deathMessage;
};

bool Load(const char* settingsPath);
void Reload();
void Connect();
void Disconnect();
void ShowLog();
void IoReady();
void Tick();
// Call while holding the GS object lock. The configuration is valid until the next reload.
const Config* ForPlayer(int index);
bool IsPlaying(int index);
void OnDeath(int victim, int killer);
void RestartAfterReset(int index);
void Log(const char* format, ...);
}
