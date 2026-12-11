#include "stdafx.h"
#include "FakeConfig.h"
#include "Gate.h"
#include "user.h"
#include <fstream>
#include <sstream>

namespace FakeOnline {
std::string AccountKey(std::string name) {
    for (char& ch : name)
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    return name;
}

namespace {
bool Quoted(std::istream& in, std::string& value) {
    in >> std::ws;
    if (in.get() != '"') return false;
    return std::getline(in, value, '"') && !in.eof() && !value.empty() &&
        value.find('\0') == std::string::npos;
}

bool EndOfRow(std::istream& in) {
    in >> std::ws;
    if (in.eof()) return true;
    return in.get() == '/' && in.get() == '/';
}

bool InRange(int n, int lo, int hi) { return n >= lo && n <= hi; }

bool ReadCharacter(std::istream& in, Roster& roster, std::set<std::string>& names) {
    Config c = {};
    if (!Quoted(in, c.account) || !Quoted(in, c.password) || !Quoted(in, c.character) ||
        c.account.size() > MAX_ACCOUNT_LEN || c.character.size() > MAX_ACCOUNT_LEN ||
        c.password.size() > 10) return false;
    if (!(in >> c.skill >> c.buffs[0] >> c.buffs[1] >> c.buffs[2] >> c.resetAuto >> c.gate
        >> c.x >> c.y >> c.attackRange >> c.moveRange >> c.returnMinutes >> c.pickItem
        >> c.pvpMode >> c.partyMode >> c.deathMessage) || !EndOfRow(in)) return false;
    if (!InRange(c.skill, 0, 65535) || !InRange(c.gate, 0, MAX_GATES-1) ||
        !InRange(c.x, 0, 255) || !InRange(c.y, 0, 255) || !InRange(c.attackRange, 0, 255) ||
        !InRange(c.moveRange, 0, 255) || !InRange(c.returnMinutes, 0, INT_MAX/60000) ||
        !InRange(c.partyMode, 0, 3)) return false;
    for (int flag : {c.resetAuto, c.pickItem, c.pvpMode, c.deathMessage})
        if (!InRange(flag, 0, 1)) return false;
    for (int skill : c.buffs) if (!InRange(skill, -1, 65535)) return false;
    return names.insert(AccountKey(c.character)).second &&
        roster.accounts.emplace(AccountKey(c.account), c).second;
}

bool ReadTable(const std::string& folder, bool messages, Roster& roster) {
    const char* name = messages ? "CustomFakeOnlineMessage.txt" : "CustomFakeOnline.txt";
    std::ifstream file(folder + name);
    if (!file) { Log("Cannot open %s", name); return false; }
    std::set<std::string> names;
    std::set<int> ids;
    int lineNumber = 0;
    for (std::string line; std::getline(file, line);) {
        ++lineNumber;
        if (lineNumber == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        size_t first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos || line.compare(first, 2, "//") == 0) continue;
        std::istringstream in(line.substr(first));
        if (line.compare(first, 3, "end") == 0) {
            in.ignore(3);
            if (EndOfRow(in)) break;
        }
        bool ok;
        if (messages) {
            int id;
            std::string message;
            ok = (in >> id) && id >= 0 && Quoted(in, message) && EndOfRow(in) &&
                message.size() < MAX_CHAT_LEN && ids.insert(id).second;
            if (ok) roster.messages.push_back(message);
        } else {
            ok = ReadCharacter(in, roster, names);
        }
        if (!ok) {
            Log("Invalid or duplicate entry in %s, line %d", name, lineNumber);
            return false;
        }
    }
    return !file.bad();
}
}

bool ReadRoster(const char* settings, Roster& result) {
    std::string path(settings);
    std::string folder = path.substr(0, path.find_last_of("\\/") + 1);
    char code[32];
    GetPrivateProfileStringA("FakeOnline", "ServerCode", "", code, sizeof(code), settings);
    std::istringstream value(code);
    if (!(value >> result.serverCode) || !EndOfRow(value) || !InRange(result.serverCode, 0, SHRT_MAX)) {
        Log("Invalid ServerCode in settings.ini");
        return false;
    }
    return ReadTable(folder, false, result) && ReadTable(folder, true, result);
}
}
