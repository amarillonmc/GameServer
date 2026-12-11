#pragma once
#include <istream>
#include <map>
#include <string>
#include <vector>

namespace StaticItemOptions {
namespace Rules {
enum Mode { Fixed, Proc, Flag };
struct Effect {
    const char* english;
    const char* chinese;
    Mode mode;
    int maxValue;
    bool characterStat;
};
const Effect* Describe(int id);
struct Item {
    int type, level, excellent, ancient, sockets, fenrir, slot;
};
struct Rule {
    int group, index, minLevel, maxLevel, excellent, ancient, sockets, fenrir, slot;
    int effect, value, chance, scope, stack;
    bool Matches(const Item& item) const;
};
typedef std::map<int, std::vector<Rule>> Table;
bool Read(std::istream& source, Table& output, std::string& error);
struct Grant {
    int effect, value, chance, scope;
};
std::vector<Grant> Collect(const Table& table, const std::vector<Item>& worn);
struct Result { int value; bool triggered; };
Result Evaluate(const std::vector<Grant>& grants, int effect, int scope, int (*draw)());
}
}
