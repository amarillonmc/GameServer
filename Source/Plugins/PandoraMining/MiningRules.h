#pragma once
#include "../GremoryCase/GremoryWire.h"
#include <map>
#include <set>
#include <string>
#include <vector>

namespace MiningRules {
struct Tool {
    int item, level, skill, luck, option, excellent, excellentCount, chanceBonus, yieldPercent, pool;
};
struct Site {
    int id, map, x, y, direction, npc, vein, server, respawn;
};
struct Stage {
    int durability, chance, yield, pool, bonusChance, bonusPool, bonusDraws;
};
struct Prize { int weight; GremoryWire::RewardSpec item; };
struct Award { GremoryWire::RewardSpec item; unsigned short count; };
struct Config {
    bool safeZone, bundle;
    int radius, delayMs, idleSeconds;
    std::vector<Tool> tools;
    std::vector<Site> sites;
    std::map<int,std::vector<Stage>> stages;
    std::map<int,std::vector<Prize>> pools;
    std::set<int> unavailableBundles;
};
bool Read(const char* ini, Config& output, std::string& error);
int Match(const Config&,int item,int level,int skill,int luck,int option,int excellent);
int Chance(const Stage&,const Tool&);
int HarvestCount(const Stage&,const Tool&);
typedef unsigned int (*Random)(unsigned int bound);
std::vector<Award> Roll(const Config&,const Stage&,const Tool&,Random);
}
