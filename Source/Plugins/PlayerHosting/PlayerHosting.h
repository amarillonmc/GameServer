#pragma once

namespace PlayerHosting {
bool Load(const char* settingsPath);
bool HandleCommand(int index, const char* text);
void Tick();
void Shutdown();
void OnDetached(int index);
void OnEnded(int index);
void SendExitNotice(int index);
}
