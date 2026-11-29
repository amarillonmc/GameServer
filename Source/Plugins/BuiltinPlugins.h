#pragma once

namespace BuiltinPlugins {
enum Id { PartyReconnectId, GremoryCaseId, EventCalendarId, Count };

void Initialize(const char* commonIni);
bool IsEnabled(Id id);
bool HandleCommand(int index, const char* text);
void Tick();
}
