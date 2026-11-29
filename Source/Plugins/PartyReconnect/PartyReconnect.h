#pragma once

namespace PartyReconnect
{
    bool Load(const char* settingsPath);
    bool OnDisconnect(int playerIndex);
    void OnCharacterReady(int playerIndex);
    void Expire();
}
