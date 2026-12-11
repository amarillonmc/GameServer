#pragma once

namespace FakeSession {
int Begin(const char* account, const char* password, const char* character);
bool Active(int index);
bool Ready(int index);
void Stop(int index);
void Tick();

// GS lifecycle hooks. Held also covers detached slots awaiting an outstanding reply.
bool Held(int index);
bool Loading(int index);
enum class NativeRequest { Login, Character };
void NativeRequestStarted(int index, NativeRequest kind);
void NativeRequestFinished(int index, NativeRequest kind);
void RequestStop(int index);
void Removed(int index);
bool FilterLogin(int index, char* account, int result, int dbNumber, int userNumber);
void AfterLogin(int index, int result);
bool FilterCharacter(int index, const char* account, const char* character);
void CharacterLoaded(int index);
}
