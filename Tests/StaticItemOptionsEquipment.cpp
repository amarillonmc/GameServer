// Win32 integration smoke. The runner supplies a private copy of the shipped config.
#include "stdafx.h"
#include "user.h"
#include "LogProc.h"
#include "Plugins/StaticItemOptions/StaticItemOptions.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
int recalculations;
std::vector<std::string> notices;
void WriteLog(char* format, ...) {
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
}
void ColorLog(BYTE, char*, ...) {}
void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void Save(const std::string& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
    Check(static_cast<bool>(out), "writing test config");
}
void Equip(CItem& item, int type, int level, int excellent) {
    item.Clear();
    item.m_Type = type;
    item.m_Level = level;
    item.m_NewOption = excellent;
    item.m_Durability = 50;
    item.m_IsValidItem = true;
}
}
void EquipmentTestCalCharacter(int index) {
    ++recalculations;
    StaticItemOptions::Rebuild(index);
}
LocalizedNotice LocalizedNotice::FromTranslations(BYTE, const char* english, const char*) {
    notices.push_back(english);
    return LocalizedNotice();
}
void LocalizedNotice::SendTo(int) const {}

int main(int argc, char** argv) {
    using namespace StaticItemOptions;
    try {
        LogAddTD = WriteLog;
        LogAddC = ColorLog;
        Check(argc == 2, "expected temporary config directory");
        const std::string dir = std::string(argv[1]) + "\\";
        const std::string path = dir + "ItemOptions.txt", ini = dir + "settings.ini";
        std::ifstream input(path, std::ios::binary);
        const std::string shipped((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        input.close();
        Check(!shipped.empty(), "missing shipped rules");
        const int index = OBJ_STARTUSERINDEX;
        CItem inventory[INVETORY_WEAR_SIZE + 1];
        auto& character = gObj[index];
        character.m_Index = index;
        character.Connected = PLAYER_PLAYING;
        character.Type = OBJ_USER;
        character.pInventory = inventory;
        Equip(inventory[0], ITEMGET(5,10), 13, 3);
        Equip(inventory[3], ITEMGET(8,0), 13, 0);

        Save(path, "0\nnot a rule\nend\n");
        Check(!Load(ini.c_str()) && !HasOptions(index), "invalid initial load activated rules");
        Save(path, shipped);
        Check(Load(ini.c_str()) && recalculations == 1, "initial load did not recalculate online player");
        Check(Value(index,7) == 30 && RollValue(index,53) == 15, "shipped armor bonuses");
        Check(!Roll(index,3,2), "PvM stun entered PvP");
        Check(HandleCommand(index,"/itemoptions 0") && notices.size() == 2 &&
            notices.back().find("[0 ON] #3") != std::string::npos &&
            notices.back().find("1.00%") != std::string::npos, "shipped weapon condition or chance");

        inventory[3].m_Level = 9;
        Rebuild(index);
        Check(Value(index,7) == 30 && Value(index,53) == 0, "armor level thresholds");
        const int beforeBreak = recalculations;
        OnBrokenEquipment(index,3);
        Check(recalculations == beforeBreak && Value(index,7) == 30, "positive durability triggered recalculation");
        inventory[3].m_Durability = 0;
        OnBrokenEquipment(index,3);
        Check(recalculations == beforeBreak + 1 && !Value(index,7), "broken armor retained its HP");
        OnBrokenEquipment(index,3);
        Check(recalculations == beforeBreak + 1, "duplicate zero durability recalculated again");
        inventory[3].m_Durability = 50;
        inventory[3].m_IsValidItem = false;
        Rebuild(index);
        Check(!Value(index,7), "invalid armor granted HP");
        inventory[INVETORY_WEAR_SIZE] = inventory[0];
        inventory[0].Clear();
        Rebuild(index);
        Check(!HasOptions(index), "backpack staff granted a worn option");

        Equip(inventory[0], ITEMGET(5,10), 13, 3);
        Equip(inventory[3], ITEMGET(8,0), 13, 0);
        Save(path, "0\n5 10 13 15 2 -1 0 -1 -1 3 0 10000 1 0\n8 0 9 15 0 -1 0 -1 -1 7 12 10000 0 0\nend\n");
        Check(Load(ini.c_str()) && Value(index,7) == 12 && !Value(index,53), "live reload retained old bonuses");
        Check(Roll(index,3,1) && !Roll(index,3,2), "guaranteed PvM proc or scope");
        inventory[0].m_NewOption = 1;
        Rebuild(index);
        Check(!Roll(index,3,1), "one excellent option passed a two-excellent requirement");
        Save(path, "0\ninvalid\nend\n");
        const int before = recalculations;
        Check(Load(ini.c_str()) && recalculations == before && Value(index,7) == 12, "invalid hot reload replaced rules");
        Save(path, shipped);
        Check(WritePrivateProfileStringA("StaticItemOptions", "ReduceEffectDuration", "0", ini.c_str()) != 0,
            "writing invalid status settings");
        Check(Load(ini.c_str()) && recalculations == before && Value(index,7) == 12 && !Value(index,53),
            "invalid status settings partially reloaded item rules");
        inventory[0].Clear();
        inventory[3].Clear();
        Rebuild(index);
        Check(!HasOptions(index) && !Value(index,7), "unequip retained bonuses");
        Equip(inventory[3], ITEMGET(8,0), 13, 0);
        Rebuild(index);
        Check(Value(index,7) == 12, "re-equip after failed reload");
        Reset(index);
        Check(!HasOptions(index) && !RollValue(index,7), "slot reset retained bonuses");
        Rebuild(index);
        Shutdown();
        Check(recalculations == before + 1 && !HasOptions(index) && !Value(index,7), "disable retained online bonuses");
        Rebuild(index);
        Check(!HasOptions(index), "disabled core reactivated worn items");
        character.Connected = 0;
        character.pInventory = nullptr;
        puts("Static item equipment, scope, reload, reset and shutdown smoke passed.");
        return 0;
    } catch (const std::exception& e) {
        fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
