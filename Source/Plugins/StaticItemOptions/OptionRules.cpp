#include "OptionRules.h"
#include <algorithm>
#include <array>
#include <set>
#include <sstream>

namespace StaticItemOptions {
namespace Rules {
namespace {
const Effect effects[] = {
    {"Reduce max HP", u8"削减最大生命", Proc, 99}, {"Slow attack speed", u8"降低攻速", Proc, 99},
    {"Freeze (5s)", u8"冰封（5秒）", Flag}, {"Stun (3s)", u8"眩晕（3秒）", Flag},
    {"Combo on hit", u8"命中触发连击", Flag}, {"Double damage", u8"双倍伤害", Flag},
    {"Attack power", u8"攻击力", Proc, 30000}, {"Max HP", u8"最大生命", Fixed, 30000, true},
    {"Defense", u8"防御力", Proc, 30000}, {"Damage reduction %", u8"伤害减免%", Proc, 100},
    {"Max AG", u8"最大AG", Fixed, 30000, true}, {"Slay monster", u8"斩杀怪物", Flag},
    {"Slay player", u8"斩杀玩家", Flag}, {"Return damage %", u8"反弹伤害%", Proc, 100},
    {}, {"Restore full HP", u8"受击回满生命", Flag},
    {"PvP cloak (3s)", u8"受击隐身（3秒）", Flag}, {"PvP lethal counter", u8"受击反杀", Flag},
    {"PvP counter (10% HP)", u8"反击削减对方当前生命10%", Flag}, {"PvP full reflect", u8"全额反伤", Flag},
    {"Resist excellent hit", u8"抵抗卓越一击", Flag}, {"Resist critical hit", u8"抵抗幸运一击", Flag},
    {"Resist double hit", u8"抵抗双倍伤害", Flag}, {"Resist defense bypass", u8"抵抗无视防御", Flag},
    {"Combo damage %", u8"连击增伤%", Proc, 100}, {"PvP absorption %", u8"玩家伤害吸收%", Proc, 100},
    {"Excellent hit", u8"卓越一击", Flag}, {"Critical hit", u8"幸运一击", Flag},
    {"Ignore defense", u8"无视防御", Flag}, {"Triple damage", u8"三倍伤害", Flag},
    {"Resist triple hit", u8"抵抗三倍伤害", Flag}, {"Invincible on hit (s)", u8"受击无敌秒数", Proc, 3600},
    {"Blind (s)", u8"致盲秒数", Proc, 3600}, {"All attributes", u8"全属性", Fixed, 30000, true},
    {"Ignore SD", u8"无视SD", Flag}, {"Skill damage", u8"技能伤害", Fixed, 30000},
    {"Paralyze (s)", u8"麻痹秒数", Proc, 3600}, {"Hit rating", u8"攻击成功率点数", Fixed, 30000},
    {"Resist SD bypass %", u8"抵抗无视SD概率%", Fixed, 100}, {"Stun resistance %", u8"眩晕抵抗率%", Fixed, 100},
    {"Combo reduction %", u8"连击减伤%", Fixed, 100}, {"Triple damage bonus %", u8"三倍增伤%", Fixed, 100},
    {}, {}, {}, {}, {}, {},
    {"Invincibility", u8"装备期间无敌", Fixed, 1}, {"Chaos mix rate", u8"合成成功率百分点", Fixed, 100, true},
    {"Monster EXP %", u8"打怪经验加成%", Fixed, 1000, true}, {"Normal drop rate %", u8"普通掉率加成%", Fixed, 1000, true},
    {}, {"Max SD", u8"最大SD", Fixed, 30000, true},
    {"Attack speed", u8"攻击速度", Fixed, 30000, true}, {}, {"PvE damage", u8"打怪伤害", Fixed, 30000}
};
static_assert(sizeof effects / sizeof *effects == 57, "IGC option indices must be stable");
bool In(int x,int a,int b) { return x >= a && x <= b; }
const char* Validate(const Rule& r) {
    if (!In(r.group,0,15) || !In(r.index,0,511) ||
        (r.index == 511 && (In(r.group,7,11) || r.group == 15))) return "invalid S6 item group/index";
    if (!In(r.minLevel,0,15) || !In(r.maxLevel,r.minLevel,15) || !In(r.excellent,0,6) ||
        !In(r.ancient,-1,1) || !In(r.sockets,0,5) || !In(r.slot,-1,11)) return "invalid equipment requirement";
    if (r.fenrir != -1 && (!(r.group == 13 && r.index == 37) ||
        (r.fenrir != 0 && r.fenrir != 1 && r.fenrir != 2 && r.fenrir != 4))) return "invalid Fenrir variant";
    const Effect* e = Describe(r.effect);
    if (!e) return "unsupported effect ID";
    if (!In(r.chance,0,10000) || !In(r.scope,0,2) || !In(r.stack,0,1)) return "invalid chance, scope or stacking";
    if (e->mode == Flag ? r.value != 0 : !In(r.value,1,e->maxValue)) return "invalid Value (flag effects use 0)";
    if (e->mode == Fixed && r.chance != 10000) return "fixed effect requires Chance=10000";
    if (e->characterStat && r.scope != 0) return "character/economy effect requires Scope=0";
    if ((r.effect == 11 || r.effect == 56) && r.scope == 2) return "PvM effect cannot use PvP scope";
    if ((r.effect == 12 || In(r.effect,16,19) || r.effect == 25 || r.effect == 34 || r.effect == 38) &&
        r.scope == 1) return "PvP effect cannot use PvM scope";
    return nullptr;
}
}
const Effect* Describe(int id) {
    return In(id,0,56) && effects[id].english ? &effects[id] : nullptr;
}
bool Read(std::istream& source, Table& output, std::string& error) {
    Table parsed;
    std::set<std::array<int,14>> seen;
    bool started = false, ended = false;
    std::string line;
    int number = 0;
    while (std::getline(source,line)) {
        ++number;
        if (number == 1 && line.compare(0,3,"\xEF\xBB\xBF") == 0) line.erase(0,3);
        line.resize((std::min)(line.size(),(std::min)(line.find_first_of(";#"),line.find("//"))));
        std::istringstream input(line);
        std::string first, extra;
        if (!(input >> first)) continue;
        error = "line " + std::to_string(number) + ": ";
        if (ended) { error += "unexpected content after end"; return false; }
        if (!started) {
            if (first != "0" || input >> extra) { error += "expected section 0"; return false; }
            started = true;
            continue;
        }
        if (first == "end" || first == "END") {
            if (input >> extra) { error += "unexpected content after end"; return false; }
            ended = true;
            continue;
        }
        std::array<int,14> fields;
        std::istringstream row(line);
        for (auto& f : fields) {
            std::string token;
            if (!(row >> token)) { error += "expected 14 integers"; return false; }
            std::istringstream number(token);
            char extraChar;
            if (!(number >> f) || number.get(extraChar)) { error += "invalid integer"; return false; }
        }
        if (row >> extra) { error += "extra column"; return false; }
        Rule r = {fields[0],fields[1],fields[2],fields[3],fields[4],fields[5],fields[6],fields[7],
                  fields[8],fields[9],fields[10],fields[11],fields[12],fields[13]};
        if (const char* problem = Validate(r)) { error += problem; return false; }
        if (!seen.insert(fields).second) { error += "duplicate rule"; return false; }
        if (seen.size() > 4096) { error += "exceeds 4096 rules"; return false; }
        parsed[r.group*512 + r.index].push_back(r);
    }
    if (!ended || source.bad()) { error = "missing end or unreadable section"; return false; }
    output.swap(parsed);
    error.clear();
    return true;
}
bool Rule::Matches(const Item& i) const {
    return i.type == group*512 + index && In(i.level,minLevel,maxLevel) && i.excellent >= excellent &&
        (ancient < 0 || ancient == i.ancient) && i.sockets >= sockets &&
        (fenrir < 0 || i.fenrir == fenrir) && (slot < 0 || slot == i.slot);
}
std::vector<Grant> Collect(const Table& table, const std::vector<Item>& worn) {
    std::map<const Rule*,int> copies;
    for (const auto& item : worn) {
        auto it = table.find(item.type);
        if (it != table.end()) for (const auto& rule : it->second)
            if (rule.Matches(item)) ++copies[&rule];
    }
    std::vector<Grant> result;
    for (const auto& entry : copies) {
        const Rule& r = *entry.first;
        int n = r.stack ? entry.second : 1;
        bool fixed = Describe(r.effect)->mode == Fixed;
        result.push_back({r.effect, r.value * (fixed ? n : 1), (std::min)(10000,r.chance*n), r.scope});
    }
    std::stable_sort(result.begin(),result.end(),[](const Grant& a,const Grant& b){ return a.effect < b.effect; });
    return result;
}
Result Evaluate(const std::vector<Grant>& grants, int effect, int scope, int (*draw)()) {
    Result result = {};
    auto it = std::lower_bound(grants.begin(),grants.end(),effect,[](const Grant& g,int id){ return g.effect < id; });
    for (; it != grants.end() && it->effect == effect; ++it) {
        if (it->scope && it->scope != scope) continue;
        if (draw && (it->chance == 0 || (it->chance < 10000 && draw() >= it->chance))) continue;
        result.triggered = true;
        result.value = (std::min)(30000, result.value + it->value);
    }
    return result;
}
}
}
