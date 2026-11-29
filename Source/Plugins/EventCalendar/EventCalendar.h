#pragma once

namespace EventCalendar {
    bool Load(const char* settingsPath);
    bool HandleCommand(int index, const char* text);
    void OpenWindow(int index, unsigned int page, unsigned int requestId);
}
