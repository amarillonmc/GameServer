#include "stdafx.h"
#include "StaticItemOptions.h"
#include "OptionRules.h"
#include "Status.h"
#include "LogProc.h"
#include "ObjCalCharacter.h"
#include "user.h"
#include "protocol.h"
#include <atomic>
#include <fstream>
#include <memory>
#include <random>
#include <sstream>

namespace StaticItemOptions {
namespace {
std::shared_ptr<const Rules::Table> current;
struct Character {
    SRWLOCK lock = SRWLOCK_INIT;
    std::atomic<bool> hasOptions{false};
    std::atomic<unsigned> equippedSlots{0};
    std::vector<Rules::Grant> active;
};
Character characters[OBJMAXUSER] = {};
bool PlayerIndex(int index) { return index >= OBJ_STARTUSERINDEX && index < OBJMAX; }
int Draw() {
    static thread_local std::mt19937 engine(std::random_device{}());
    return std::uniform_int_distribution<int>(0,9999)(engine);
}
Rules::Item Snapshot(CItem& item,int slot) {
    const bool fenrir = item.m_Type == ITEMGET(13,37);
    const int sockets = IsSlotItem(item.m_Type) ?
        (item.m_ItemSlot1 != 0) + (item.m_ItemSlot2 != 0) + (item.m_ItemSlot3 != 0) +
        (item.m_ItemSlot4 != 0) + (item.m_ItemSlot5 != 0) : 0;
    return {item.m_Type,item.m_Level,fenrir ? 0 : getNumberOfExcOptions(item.m_NewOption & 63),
            item.IsSetItem() != 0,sockets,fenrir ? item.m_NewOption & 7 : -1,slot};
}
bool Eligible(CItem& item) { return item.IsItem() && item.m_IsValidItem && item.m_Durability > 0; }
void RecalculateOnline() {
    for (int i = OBJ_STARTUSERINDEX; i < OBJMAX; ++i)
        if (gObj[i].Type == OBJ_USER && gObj[i].Connected == PLAYER_PLAYING && gObj[i].pInventory) gObjCalCharacter(i);
}
Rules::Result Lookup(int index,int effect,int context,int (*draw)()) {
    if (!HasOptions(index)) return {};
    Character& c = characters[index - OBJ_STARTUSERINDEX];
    AcquireSRWLockShared(&c.lock);
    auto result = Rules::Evaluate(c.active,effect,context,draw);
    ReleaseSRWLockShared(&c.lock);
    return result;
}
void Tell(int index,const char* en,const char* zh) {
    LocalizedNotice::FromTranslations(1,en,zh).SendTo(index);
}
void Usage(int index) {
    Tell(index,"/itemoptions [slot 0-11] or /itemoptions item <group> <index> [page]",
               u8"/itemoptions [穿戴格0-11] 或 /itemoptions item 组 编号 [页]");
}
struct DisplayRow { const Rules::Rule* rule; int slot; bool matched; };
void Show(int index,const DisplayRow& row,bool preview) {
    const auto& r = *row.rule;
    const auto* e = Rules::Describe(r.effect);
    char en[230], zh[300], where[30], state[36];
    if (preview) { strcpy_s(where,""); strcpy_s(state,""); }
    else {
        sprintf_s(where,"[%d %s] ",row.slot,row.matched ? "ON" : "OFF");
        sprintf_s(state,u8"[%d %s] ",row.slot,row.matched ? u8"生效" : u8"未激活");
    }
    const char* scope = r.scope == 1 ? " PvM" : (r.scope == 2 ? " PvP" : "");
    char amount[24] = {}, chance[24] = {};
    if (e->mode != Rules::Flag) sprintf_s(amount," %d",r.value);
    if (e->mode != Rules::Fixed) sprintf_s(chance," | %d.%02d%%",r.chance/100,r.chance%100);
    sprintf_s(en,"%s#%d %s%s%s%s",where,r.effect,e->english,amount,scope,chance);
    sprintf_s(zh,u8"%s#%d %s%s%s%s",state,r.effect,e->chinese,amount,scope,chance);
    Tell(index,en,zh);
    if (!preview && row.matched) return;
    sprintf_s(en,"  +%d~%d, Exc>=%d, sockets>=%d, ancient=%d, Fenrir=%d, slot=%d",
        r.minLevel,r.maxLevel,r.excellent,r.sockets,r.ancient,r.fenrir,r.slot);
    sprintf_s(zh,u8"  +%d~%d，卓越≥%d，孔≥%d，套装=%d，芬里尔=%d，穿戴格=%d",
        r.minLevel,r.maxLevel,r.excellent,r.sockets,r.ancient,r.fenrir,r.slot);
    Tell(index,en,zh);
}
bool Number(const std::string& field,int& number) {
    char extra;
    std::istringstream input(field);
    return (input >> number) && !(input >> extra);
}
}
void Reset(int index) {
    if (!PlayerIndex(index)) return;
    Character& c = characters[index - OBJ_STARTUSERINDEX];
    AcquireSRWLockExclusive(&c.lock);
    c.active.clear();
    c.equippedSlots.store(0,std::memory_order_release);
    c.hasOptions.store(false,std::memory_order_release);
    ReleaseSRWLockExclusive(&c.lock);
}
void Shutdown() {
    if (!std::atomic_exchange(&current,std::shared_ptr<const Rules::Table>())) return;
    RecalculateOnline();
    for (int i = OBJ_STARTUSERINDEX; i < OBJMAX; ++i)
        if (gObj[i].Connected != PLAYER_PLAYING) Reset(i);
}
bool Load(const char* ini) {
    std::string dir(ini);
    dir.resize(dir.find_last_of("/\\")+1);
    std::ifstream input(dir+"ItemOptions.txt");
    auto table = std::make_shared<Rules::Table>();
    std::string error;
    if (!input || !Rules::Read(input,*table,error)) {
        LogAddTD("[StaticItemOptions] %sItemOptions.txt: %s",dir.c_str(),input.is_open() ? error.c_str() : "cannot open");
        // A bad edit during a reload keeps the last working rules and live bonuses.
        return static_cast<bool>(std::atomic_load(&current));
    }
    if (!Status::Configure(ini)) return static_cast<bool>(std::atomic_load(&current));
    std::atomic_store(&current,std::shared_ptr<const Rules::Table>(table));
    RecalculateOnline();
    size_t count = 0;
    for (const auto& entry : *table) count += entry.second.size();
    LogAddTD("[StaticItemOptions] Loaded %u rules for %u item types",(unsigned)count,(unsigned)table->size());
    return true;
}
void Rebuild(int index) {
    if (!PlayerIndex(index)) return;
    Character& c = characters[index - OBJ_STARTUSERINDEX];
    for (;;) {
        auto table = std::atomic_load(&current);
        std::vector<Rules::Grant> next;
        unsigned equippedSlots = 0;
        if (table && !table->empty() && gObj[index].Type == OBJ_USER && gObj[index].pInventory) {
            std::vector<Rules::Item> worn;
            for (int i=0; i<INVETORY_WEAR_SIZE; ++i) {
                auto& item = gObj[index].pInventory[i];
                if (Eligible(item) && table->count(item.m_Type)) {
                    worn.push_back(Snapshot(item,i));
                    equippedSlots |= 1U << i;
                }
            }
            next = Rules::Collect(*table,worn);
        }
        AcquireSRWLockExclusive(&c.lock);
        const bool same = table == std::atomic_load(&current);
        if (same) {
            c.active.swap(next);
            c.equippedSlots.store(equippedSlots,std::memory_order_release);
            c.hasOptions.store(!c.active.empty(),std::memory_order_release);
        }
        ReleaseSRWLockExclusive(&c.lock);
        if (same) return;
    }
}
bool HasOptions(int index) {
    return PlayerIndex(index) && characters[index-OBJ_STARTUSERINDEX].hasOptions.load(std::memory_order_acquire);
}
void OnBrokenEquipment(int index,int slot) {
    if (slot < 0 || slot >= INVETORY_WEAR_SIZE || !HasOptions(index)) return;
    const unsigned slots = characters[index-OBJ_STARTUSERINDEX].equippedSlots.load(std::memory_order_acquire);
    if ((slots & (1U << slot)) && gObj[index].pInventory && gObj[index].pInventory[slot].m_Durability <= 0)
        gObjCalCharacter(index);
}
int Value(int index,int effect,int context) { return Lookup(index,effect,context,nullptr).value; }
int RollValue(int index,int effect,int context) { return Lookup(index,effect,context,Draw).value; }
bool Roll(int index,int effect,int context) { return Lookup(index,effect,context,Draw).triggered; }

bool HandleCommand(int index,const char* text) {
    std::istringstream args(text ? text : "");
    std::string command, arg, tail;
    if (!(args >> command) || _stricmp(command.c_str(),"/itemoptions")) return false;
    auto table = std::atomic_load(&current);
    if (!table || !PlayerIndex(index) || !gObj[index].pInventory) return true;
    std::vector<DisplayRow> rows;
    int page=1, slot=-1, group=0, itemId=0;
    args >> arg;
    bool preview = !_stricmp(arg.c_str(),"item");
    if (preview) {
        if (!(args >> group >> itemId) || !IsValidItemPosition(group,itemId)) { Usage(index); return true; }
        auto found = table->find(ITEMGET(group,itemId));
        if (found != table->end()) for (const auto& r : found->second) rows.push_back({&r,-1,false});
    } else {
        if (!arg.empty() && _stricmp(arg.c_str(),"all") && (!Number(arg,slot) || slot<0 || slot>=INVETORY_WEAR_SIZE)) {
            Usage(index); return true;
        }
        for (int i=0; i<INVETORY_WEAR_SIZE; ++i) {
            if (slot>=0 && i!=slot) continue;
            CItem& item=gObj[index].pInventory[i];
            if (!item.IsItem()) continue;
            auto found=table->find(item.m_Type);
            if (found==table->end()) continue;
            auto worn=Snapshot(item,i);
            for (const auto& r : found->second) rows.push_back({&r,i,Eligible(item) && r.Matches(worn)});
        }
    }
    if ((args >> tail) && (!Number(tail,page) || page<1 || args >> tail)) { Usage(index); return true; }
    if (rows.empty()) {
        Tell(index,"No static item rules for this selection.",u8"这些装备没有配置静态词条。"); return true;
    }
    int pages=(static_cast<int>(rows.size())+3)/4;
    if (page>pages) { Usage(index); return true; }
    char en[150], zh[180];
    sprintf_s(en,"Item options %d/%d. Page: /itemoptions %s <page>",page,pages, arg.empty() ? "all" : (preview ? "item <group> <index>" : arg.c_str()));
    sprintf_s(zh,u8"装备词条 %d/%d页。翻页 /itemoptions %s 页码",page,pages,arg.empty() ? "all" : (preview ? u8"item 组 编号" : arg.c_str()));
    Tell(index,en,zh);
    for (int i=(page-1)*4; i<(std::min)(page*4,(int)rows.size()); ++i) Show(index,rows[i],preview);
    return true;
}
}
