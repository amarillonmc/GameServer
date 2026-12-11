#pragma once
#include "FakeOnline.h"
#include <map>
#include <vector>

namespace FakeOnline {
struct Roster {
    std::map<std::string, Config> accounts;
    std::vector<std::string> messages;
    int serverCode = -1;
};
std::string AccountKey(std::string name);
bool ReadRoster(const char* settings, Roster& result);
}
