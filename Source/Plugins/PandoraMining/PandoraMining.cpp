#include "stdafx.h"
#include "PandoraMining.h"
#include "MiningRewards.h"
#include "MiningRules.h"
#include "../GremoryCase/GremoryCase.h"
#include "../PluginWindow.h"
#include "user.h"
#include "GameMain.h"
#include "MapServerManager.h"
#include "ObjCalCharacter.h"
#include "DSProtocol.h"
#include "protocol.h"
#include "LargeRand.h"
#include "LogProc.h"
#include <atomic>
#include <list>
#include <mutex>

namespace PandoraMining {
namespace {
using MiningRules::Site;
using MiningRules::Stage;
typedef GremoryCase::InventorySaveLock Guard;
struct Node {
    Site site;
    int object=-1, owner=-1;
    DWORD stamp=0;
    unsigned generation=0;
    ULONGLONG nextSpawn=0;
    bool spawnedOnce=false;
};
struct Session {
    size_t node;
    unsigned generation, revision;
    std::string account, name;
    int stage=0, tool=-1;
    DWORD serial=0;
    MiningRewards::BatchId id={};
    ULONGLONG expires=0, nextSwing=0;
};
// Only used when the durable journal is temporarily unwritable. A disconnect
// or configuration reload must not discard a collection already submitted.
struct Grant {
    MiningRewards::BatchId id;
    std::string account, name;
    std::vector<MiningRewards::Line> lines;
    ULONGLONG retry;
};
MiningRules::Config config;
std::vector<Node> nodes;
std::map<int,Session> sessions;
std::list<Grant> pending;
// Load runs before the first IOCP critical-section initialization. Publish
// configuration independently; live operations acquire the game lock first.
std::recursive_mutex stateMutex;
typedef std::lock_guard<std::recursive_mutex> StateGuard;
std::atomic<bool> configured(false), worldReady(false);
bool reportedInitial=false, reportRecovery=false;
unsigned revisionCounter=0;
unsigned Revision() { if (!++revisionCounter) ++revisionCounter; return revisionCounter; }
unsigned Dice(unsigned bound) { return GetLargeRand()%bound; }
bool Own(const Node& n) {
    if (!OBJMAX_RANGE(n.object)) return false;
    const OBJECTSTRUCT& o=gObj[n.object];
    return o.Type==OBJ_NPC && o.Class==n.site.npc && o.Connected==PLAYER_PLAYING &&
        o.ConnectCheckTime==n.stamp && o.MapNumber==n.site.map && o.StartX==n.site.x && o.StartY==n.site.y;
}
bool Tile(int map,int x,int y) {
    if (!MAX_MAP_RANGE(map) || !MapC[map].m_attrbuf) return false;
    const BYTE attr=MapC[map].GetAttr(x,y);
    return !(attr&12) && (!config.safeZone || (attr&1));
}
bool Near(int index,const Node& n) {
    if (!OBJMAX_RANGE(index) || !Own(n)) return false;
    const OBJECTSTRUCT& p=gObj[index];
    const OBJECTSTRUCT& ore=gObj[n.object];
    int dx=p.X-n.site.x, dy=p.Y-n.site.y;
    return ore.Live && ore.X==n.site.x && ore.Y==n.site.y && p.Type==OBJ_USER && p.Connected==PLAYER_PLAYING &&
        p.MapNumber==n.site.map && p.Live && !p.DieRegen && !p.Teleport && p.CloseType==-1 &&
        !p.m_bMapSvrMoveQuit && !p.m_bMapAntiHackMove && p.pInventory && dx*dx+dy*dy<=config.radius*config.radius &&
        Tile(n.site.map,n.site.x,n.site.y) && Tile(p.MapNumber,p.X,p.Y);
}
bool Available(int index) {
    const OBJECTSTRUCT& p=gObj[index];
    return !p.pTransaction && !p.m_IfState.use && !p.m_bPShopOpen && !p.m_bPShopTransaction && !GremoryCase::IsClaimPending(index);
}
bool Current(int index,const Session& s,ULONGLONG now) {
    if (s.node>=nodes.size() || s.expires<=now) return false;
    const Node& n=nodes[s.node];
    return n.generation==s.generation && Near(index,n) && s.name==gObj[index].Name && s.account==gObj[index].AccountID;
}
void Retire(Node& n,ULONGLONG now) {
    const int object=Own(n)?n.object:-1;
    n.owner=-1; n.object=-1;
    n.nextSpawn=now+1000ULL*n.site.respawn;
    if (object>=0) gObjDel(object);
}
void End(int index,ULONGLONG now) {
    auto it=sessions.find(index);
    if (it==sessions.end()) return;
    Node& n=nodes[it->second.node];
    const bool owner=n.generation==it->second.generation && n.owner==index;
    sessions.erase(it);
    if (owner) Retire(n,now);
}
void Spawn(Node& n,ULONGLONG now) {
    const Site& s=n.site;
    n.nextSpawn=now+5000;
    if (!Tile(s.map,s.x,s.y)) return;
    const int index=gObjAddMonster(s.map);
    if (!OBJMAX_RANGE(index)) return;
    OBJECTSTRUCT& o=gObj[index];
    o.m_PosNum=-1; o.MapNumber=(BYTE)s.map;
    o.X=o.TX=o.m_OldX=o.StartX=(BYTE)s.x;
    o.Y=o.TY=o.m_OldY=o.StartY=(BYTE)s.y;
    if (!gObjSetMonster(index,s.npc,"PandoraMining")) { gObjDel(index); return; }
    o.Dir=(BYTE)s.direction; o.m_MoveRange=0; o.ShopNumber=-1;
    n.object=index; n.stamp=o.ConnectCheckTime; n.owner=-1; n.generation=Revision();
    n.spawnedOnce=Own(n) && o.Live;
}
void PrepareWorld() {
    for (int id:{30,31,136,137,138,139,140,141,142,143}) {
        const int pack=ITEMGET(12,id);
        if ((!ReadConfig.S6E2 && id>=136) || !::IsItem(pack)) config.unavailableBundles.insert(pack);
    }
    for (const auto& pair:config.pools) for (const auto& prize:pair.second)
        if (!::IsItem(prize.item.item)) {
            LogAddTD("[Mining] Unknown reward item %d, mining disabled",prize.item.item); configured=false; return;
        }
    for (const auto& t:config.tools) if (!::IsItem(t.item)) {
        LogAddTD("[Mining] Unknown tool %d, mining disabled",t.item); configured=false; return;
    }
    for (const Site& s:config.sites) {
        if ((s.server!=2 && s.server!=GS_CASTLE) || !MAX_MAP_RANGE(s.map) || !g_MapServerManager.CheckMapCanMove(s.map)) continue;
        if (!IsNpcMonsterClass(s.npc) || !gMAttr.GetAttr(s.npc) || !Tile(s.map,s.x,s.y)) {
            LogAddTD("[Mining] Skipped site %d: invalid NPC/terrain at %d %d %d",s.id,s.map,s.x,s.y); continue;
        }
        Node n; n.site=s; nodes.push_back(n);
    }
    worldReady=true;
    LogAddTD("[Mining] Registered %u sites on this server",(unsigned)nodes.size());
}
int ToolFor(int index,const Session& s) {
    CItem& w=gObj[index].pInventory[0];
    if (!w.IsItem()) return -1;
    const int rule=MiningRules::Match(config,w.m_Type,w.m_Level,w.m_SkillOption,w.m_LuckOption,w.m_Z28Option,w.m_NewOption);
    if (s.tool>=0 && (w.m_Number!=s.serial || rule!=s.tool)) return -1;
    return rule;
}
void Message(int index,unsigned request,const char* en,const char* zh) {
    PluginWindow::MiningState(index,0,0,5,false,false,en,zh,request);
}
void Snapshot(int index,const Session& s,unsigned request,const char* hintEn="",const char* hintZh="") {
    const Node& n=nodes[s.node];
    const auto& stages=config.stages.at(n.site.vein);
    const int max=(int)stages.size(), rule=ToolFor(index,s);
    int dur=rule>=0?(int)gObj[index].pInventory[0].m_Durability:0;
    const int cost=s.stage<max?stages[s.stage].durability:0;
    const int chance=s.stage<max && rule>=0?MiningRules::Chance(stages[s.stage],config.tools[rule]):0;
    const bool busy=n.owner>=0 && n.owner!=index;
    const bool available=Available(index) && !busy;
    const int yield=s.stage?MiningRules::HarvestCount(stages[s.stage-1],config.tools[s.tool]):0;
    const char* en=hintEn; const char* zh=hintZh;
    if (!*en) {
        if (busy) { en="Another miner is using this vein."; zh=u8"这条矿脉正由其他玩家开采。"; }
        else if (!available) { en="Finish your current transaction first."; zh=u8"请先结束当前交易或操作。"; }
        else if (s.stage==max) { en="Final stage reached. Collect your ore."; zh=u8"已到最终阶段，可以收矿。"; }
        else if (rule<0) { en=s.stage?"Re-equip your original mining weapon.":"Equip a mining weapon in your right hand."; zh=s.stage?u8"请重新装备本次开采的武器。":u8"请在右手装备采矿武器。"; }
        else if (dur<cost) { en="Insufficient durability."; zh=u8"武器耐久不足。"; }
    }
    char english[350],chinese[350];
    const char* veinEn=n.site.vein==605?"Blue":n.site.vein==606?"Purple":n.site.vein==607?"Gold":"Custom";
    const char* veinZh=n.site.vein==605?u8"蓝":n.site.vein==606?u8"紫":n.site.vein==607?u8"金":u8"自定义";
    sprintf_s(english,"%s vein #%d | Stage %d/%d\nDurability %d | Next cost %d | Chance %d.%02d%%\nCollectible yield: %d\n%s",
        veinEn,n.site.id,s.stage,max,dur,cost,chance/100,chance%100,yield,en);
    sprintf_s(chinese,u8"%s色矿脉 #%d | 阶段 %d/%d\n耐久 %d | 下次消耗 %d | 成功率 %d.%02d%%\n可收产量 %d\n%s",
        veinZh,n.site.id,s.stage,max,dur,cost,chance/100,chance%100,yield,zh);
    PluginWindow::MiningState(index,s.revision,s.stage,max,available && s.stage<max && rule>=0 && dur>=cost,
        available && s.stage>0,english,chinese,request);
}
bool Journal(const Grant& g) {
    return MiningRewards::Enqueue(g.id,g.account.c_str(),g.name.c_str(),g.lines.data(),(unsigned)g.lines.size());
}
void Collect(int index,const Session& s,unsigned request,ULONGLONG now) {
    const Stage& level=config.stages.at(nodes[s.node].site.vein)[s.stage-1];
    Grant grant={s.id,s.account,s.name,{},now+5000};
    for (const auto& a:MiningRules::Roll(config,level,config.tools[s.tool],Dice)) grant.lines.push_back({a.item,a.count});
    const bool saved=Journal(grant);
    if (!saved) pending.push_back(std::move(grant));
    End(index,now);
    if (saved) Message(index,request,"Ore saved. Collect your reward from the Reward Bot or Gremory Case.",u8"收矿已保存。可前往奖励机器人或预言之盒领取。");
    else Message(index,request,"Settlement queued for retry on this server.",u8"本服正在重试保存本次收矿。");
}
}
bool Load(const char* ini) {
    MiningRules::Config next; std::string error;
    if (!MiningRules::Read(ini,next,error)) { LogAddTD("[Mining] %s",error.c_str()); return false; }
    StateGuard state(stateMutex);
    config=std::move(next); configured=true; return true;
}
void Shutdown() {
    {
        StateGuard state(stateMutex);
        configured=false;
        if (!worldReady) return;
    }
    Guard lock;
    StateGuard state(stateMutex);
    worldReady=false;
    sessions.clear();
    for (Node& n:nodes) if (Own(n)) Retire(n,GetTickCount64());
    nodes.clear();
    reportedInitial=reportRecovery=false;
}
void Tick() {
    Guard lock;
    StateGuard state(stateMutex);
    const ULONGLONG now=GetTickCount64();
    for (auto it=pending.begin();it!=pending.end();) {
        if (now<it->retry) { ++it; continue; }
        if (Journal(*it)) it=pending.erase(it);
        else { it->retry=now+5000; ++it; }
    }
    if (!configured) return;
    if (!worldReady) PrepareWorld();
    if (!worldReady) return;
    for (auto it=sessions.begin();it!=sessions.end();) {
        const int index=it->first; const bool expired=!Current(index,it->second,now); ++it;
        if (expired) End(index,now);
    }
    for (Node& n:nodes) {
        if (n.object>=0 && (!Own(n) || !gObj[n.object].Live)) Retire(n,now);
        if (n.object<0 && n.nextSpawn<=now) Spawn(n,now);
    }
    if (!reportedInitial || reportRecovery) {
        unsigned live=0, spawned=0;
        for (const Node& n:nodes) {
            if (n.spawnedOnce) ++spawned;
            if (Own(n) && gObj[n.object].Live) ++live;
        }
        if (!reportedInitial || spawned==nodes.size()) {
            LogAddTD("[Mining] %s spawn check: %u/%u NPCs live, %u sites spawned",
                reportedInitial?"Recovered":"Initial",live,(unsigned)nodes.size(),spawned);
            reportedInitial=true; reportRecovery=spawned<nodes.size();
        }
    }
}
void Leave(int index) {
    if (!worldReady) return;
    Guard lock;
    StateGuard state(stateMutex);
    End(index,GetTickCount64());
}
void NpcRemoved(int index) {
    if (!worldReady) return;
    Guard lock;
    StateGuard state(stateMutex);
    for (Node& n:nodes) if (n.object==index) {
        n.object=n.owner=-1;
        n.nextSpawn=GetTickCount64()+1000ULL*n.site.respawn;
        return;
    }
}
bool Talk(int index,int npc) {
    if (!worldReady || !OBJMAX_RANGE(index)) return false;
    Guard lock;
    StateGuard state(stateMutex);
    if (!configured) return false;
    for (size_t i=0;i<nodes.size();++i) {
        Node& n=nodes[i];
        if (n.object!=npc || !Own(n)) continue;
        if (!Near(index,n)) return true;
        const ULONGLONG now=GetTickCount64();
        auto it=sessions.find(index);
        if (it!=sessions.end() && (!Current(index,it->second,now) || (it->second.node!=i && !it->second.stage))) {
            End(index,now); it=sessions.end();
        }
        if (it==sessions.end() && Own(n)) {
            Session s={i,n.generation,Revision(),gObj[index].AccountID,gObj[index].Name};
            s.expires=now+1000ULL*config.idleSeconds;
            sessions.emplace(index,std::move(s));
        }
        PluginWindow::MiningOffer(index); return true;
    }
    return false;
}
void WindowRequest(int index,unsigned action,unsigned revision,unsigned request) {
    if (!OBJMAX_RANGE(index) || !request) return;
    Guard lock;
    StateGuard state(stateMutex);
    const ULONGLONG now=GetTickCount64();
    auto it=sessions.find(index);
    if (!configured || !worldReady || it==sessions.end() || !Current(index,it->second,now)) {
        End(index,now);
        Message(index,request,"Approach and select a mining vein.",u8"请走近并点击矿脉。"); return;
    }
    Session& s=it->second;
    Node& n=nodes[s.node];
    if (action==1 || s.revision!=revision || !Available(index) || (n.owner>=0 && n.owner!=index)) {
        Snapshot(index,s,request); return;
    }
    if (action==4 && s.stage>0) { Collect(index,s,request,now); return; }
    const auto& stages=config.stages.at(n.site.vein);
    const int rule=ToolFor(index,s);
    if (action!=3 || s.stage>=(int)stages.size() || rule<0) { Snapshot(index,s,request); return; }
    if (s.nextSwing>now) { Snapshot(index,s,request,"Wait before swinging again.",u8"请稍候再挥动武器。"); return; }
    const Stage& level=stages[s.stage];
    CItem& w=gObj[index].pInventory[0];
    if (w.m_Durability<level.durability) { Snapshot(index,s,request); return; }
    if (!s.stage) {
        if (!MiningRewards::NewId(s.id)) { Snapshot(index,s,request,"Try again in a moment.",u8"请稍后再试。"); return; }
        s.tool=rule; s.serial=w.m_Number; n.owner=index;
    }
    w.m_Durability-=(float)level.durability;
    GCItemDurSend(index,0,(BYTE)w.m_Durability,0);
    if (w.CheckDurabilityState()) gObjCalCharacter(index);
    GDUserItemSave(&gObj[index]);
    PluginWindow::MiningSwing(index,n.object);
    if (Dice(10000)>=(unsigned)MiningRules::Chance(level,config.tools[rule])) {
        End(index,now);
        Message(index,request,"Mining failed. This vein's uncollected yield was lost.",u8"开采失败，本矿脉尚未收取的产物已失去。"); return;
    }
    ++s.stage; s.revision=Revision(); s.nextSwing=now+config.delayMs; s.expires=now+1000ULL*config.idleSeconds;
    Snapshot(index,s,request);
}
}
