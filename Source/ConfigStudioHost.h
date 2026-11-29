#pragma once

// The main GS window owns configuration state and dispatches reloads on its
// usual thread. The editor runs on a separate STA in this same process.
namespace ConfigStudioHost
{
    enum EventGate { RaklionMonsters=1, ImperialMonsters, BlueMonsters, SummerMonsters,
                     ChristmasMonsters, SkyMonsters, BossMonsters, SwampMonsters };
    int ReadEventGate(unsigned gate);
    void Initialize(HWND window, bool castle, const char (*data)[256], size_t dataCount,
                    const char (*shops)[256], size_t shopCount, const char (*bags)[256], size_t bagCount);
    void Open(HWND window);
    void Closing();
    bool HandleMessage(UINT message, WPARAM wp, LPARAM lp, bool (*dispatch)(int), LRESULT& result);
}
