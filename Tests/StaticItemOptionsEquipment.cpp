// Win32 integration smoke. The runner supplies a private copy of the shipped config.
#include "stdafx.h"
#include "user.h"
#include "LogProc.h"
#include "CompanionPet.h"
#include "Plugins/StaticItemOptions/StaticItemOptions.h"
#include "Plugins/StaticItemOptions/Stats.h"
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
void CheckFlicker(int index, CItem* inventory) {
    using namespace StaticItemOptions;
    auto& owner = gObj[index];
    auto& pet = inventory[8];
    auto& bag = inventory[INVETORY_WEAR_SIZE];
    constexpr int type = ITEMGET(13,CompanionPet::CampoFlicker);
    static_assert(type == 6856, "Campo Flicker must stay 13/200");
    ReadConfig.S6E1 = TRUE;
    // The test runner works in a private directory. Model fresh starts because
    // OpenItemScript keeps the maximum across reloads in the same process.
    char probe[] = "pet-drop-range.txt";
    const std::string fields = " \"Fixture\" 1 255 0 0 0 0 0 0 0 0 1 1 1 1 1 1 1\n";
    for (int drop : {0,1}) {
        Save(probe, "13\n199 8 0 1 1 0 0 0" + fields +
                    "200 8 0 1 1 0 0 " + std::to_string(drop) + fields + "end\n");
        g_MaxItemIndexOfEachItemType[13] = 0;
        Check(OpenItemScript(probe) && g_MaxItemIndexOfEachItemType[13] == (drop ? 200 : 199),
              "only the undroppable Flicker may be excluded from the sampling range");
    }
    g_MaxItemIndexOfEachItemType[13] = 0;
    char script[] = "item(New).txt";
    Check(OpenItemScript(script) && ItemGetNumberMake(13,200)==type, "missing 13/200 server item");
    int originalMaximum = 0;
    for (int id=0; id<MAX_SUBTYPE_ITEMS; ++id)
        if (id!=200 && ItemAttribute[ITEMGET(13,id)].HaveItemInfo) originalMaximum = id;
    Check(originalMaximum>0 && g_MaxItemIndexOfEachItemType[13]==originalMaximum,
          "Campo Flicker changed the original random loot range");
    const auto& definition = ItemAttribute[type];
    Check(definition.HaveItemInfo && !strcmp(definition.Name,"Campo Flicker") &&
          definition.ItemSlot == 8 && definition.Width == 1 && definition.Height == 1 &&
          definition.MondownFlag == 0 && GetLevelItem(13,200,100) == -1, "wrong pet item definition");
    for (auto allowed : definition.RequireClass) Check(allowed == 1, "missing pet class flag");
    Equip(bag,type,0,0);
    Rebuild(index);
    Check(!Value(index,50), "carried pet granted XP");
    pet = bag;
    bag.Clear();
    Rebuild(index);
    Check(Value(index,50)==50, "missing or doubled pet XP");
    owner.m_wExprienceRate = 100;
    owner.m_btDisableExpGain = false;
    Stats::ApplyDerived(&owner);
    Check(owner.m_wExprienceRate==150, "pet XP on base rate");
    owner.m_wExprienceRate = 125;
    Stats::ApplyDerived(&owner);
    Check(owner.m_wExprienceRate==175, "pet adds percentage points");
    owner.m_btDisableExpGain = true;
    Stats::ApplyDerived(&owner);
    Check(owner.m_wExprienceRate==175, "pet overrode disabled XP");
    owner.m_btDisableExpGain = false;
    owner.m_wExprienceRate = 100;

    // Both native encoders split the group and the index over three bytes.
    BYTE wire[12], db[16];
    ItemByteConvert(wire,pet);
    wire[1] = 8 << 4; // equipment-change frame
    Check((wire[0] | ((wire[3]&0x80)*2) | ((wire[5]&0xF0)*32)) == type &&
          (wire[1]>>4) == 8 && wire[2]==50, "equipment-change type or durability");
    ItemByteConvert16(db,&pet,1);
    int saved = db[0] | ((db[7]&0x80)*2) | ((db[9]&0xF0)*32);
    Check(saved==type && db[2]==50 && (db[9]>>4)==13, "16-byte pet save format");
    // TitanLinkServer sends bytes 0,1,7,9 for each preview item.
    const BYTE preview[4] = {db[0],db[1],db[7],db[9]};
    Check((preview[3]>>4)==13 && (preview[0]+(preview[2]&0x80)*2)==200,
          "character-list item code");
    for (int low=0; low<32; ++low) {
        BYTE list[18]{};
        char world[18]{};
        list[5]=0xFF; world[5]=static_cast<char>(0xFF);
        list[10]=0x34; world[10]=0x34;
        list[16]=static_cast<BYTE>(0x20 | low); world[16]=static_cast<char>(0x20 | low);
        list[17]=0x34; world[17]=0x34;
        CompanionPet::SetFlicker(list,CompanionPet::Scene::CharacterList);
        CompanionPet::SetFlicker(world,CompanionPet::Scene::World);
        Check(list[5]==0xFC && static_cast<BYTE>(world[5])==0xFC &&
              list[10]==0x34 && world[10]==0x35 && list[16]==(0xC0|low) &&
              static_cast<BYTE>(world[16])==list[16] && list[17]==0x34 && world[17]==0x34,
              "companion appearance overwrote unrelated bits");
    }

    pet.m_IsValidItem = false;
    Rebuild(index);
    Check(!Value(index,50), "invalid pet granted XP");
    pet.m_IsValidItem = true;
    Rebuild(index);
    pet.m_Durability = 0;
    OnBrokenEquipment(index,8);
    Check(!Value(index,50), "broken pet granted XP");
    for (int id : {0,1,2,3,4,37,64,65,67,80,106,123}) {
        Equip(pet,ITEMGET(13,id),0,0);
        Rebuild(index);
        Check(!Value(index,50), "native pet inherited the Flicker rule");
    }
    Equip(pet,saved,0,0);
    Rebuild(index);
    Check(Value(index,50)==50, "re-equipping saved pet");
    pet.Clear();
    Rebuild(index);
    Check(!Value(index,50), "unequipped pet granted XP");
    puts("Campo Flicker: appearance, wire, save, change, durability, XP and native pet checks passed.");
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
        CheckFlicker(index, inventory);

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
