#include "stdafx.h"
#include "FakeBehavior.h"
#include "FakeOnline.h"
#include "../PlayerHosting/PlayerHostSession.h"
#include "GameMain.h"
#include "Gate.h"
#include "MapServerManager.h"
#include "MagicDamage.h"
#include "ObjUseSkill.h"
#include "ObjAttack.h"
#include "ResetSystem.h"
#include "CustomJewels.h"
#include "LogProc.h"
#include "../common/SetItemOption.h"
#include <memory>
#include <queue>

namespace {
using FakeOnline::Config;
struct RouteSearch {
    // Lower estimated total cost, then lower remaining distance, wins ties.
    typedef std::pair<int,std::pair<int,int> > Node;
    std::priority_queue<Node> open;
    std::vector<int> cost, parent;
    int start;
    explicit RouteSearch(int tile) : cost(65536,INT_MAX), parent(65536,-1), start(tile) {}
};
struct Behavior {
    bool returning = true;
    int gate = -1, map = -1, homeX = -1, homeY = -1, routeMap = -1, destination = -1;
    int attacker = -1, attackerDb = -1, inviteCursor = 0, lootCursor = 0;
    int party = -1, members = 0, lastSkill = -1;
    ULONGLONG pursuitUntil = 0, lastHome = 0, nextGate = 0, nextRoute = 0;
    ULONGLONG nextAttack = 0, nextInvite = 0, nextWander = 0, nextReset = 0;
    ULONGLONG nextLoot = 0, nextBuff = 0, nextAttackLog = 0;
    std::vector<int> route; // Last tile is the next one to walk.
    std::unique_ptr<RouteSearch> search;
};
std::map<int, Behavior> players;

int Distance(int x, int y, int tx, int ty) {
    return (std::max)(abs(tx-x), abs(ty-y));
}
bool Active(const OBJECTSTRUCT& o) {
    return o.Connected == PLAYER_PLAYING && o.Live && !o.DieRegen && !o.RegenOk &&
        !o.Teleport && o.CloseCount < 0 && !o.m_bMapSvrMoveQuit;
}
bool User(int n) { return n >= OBJ_STARTUSERINDEX && n < OBJMAX && gObj[n].Type == OBJ_USER; }
int PartySize(int n) { return n >= 0 && gParty.IsParty(n) ? gParty.GetCount(n) : 0; }

bool Walkable(MapClass& map, int x, int y) {
    return x >= 0 && y >= 0 && x < map.m_width && y < map.m_height && !(map.GetAttr(x,y) & 12);
}
// The game's normal path packet holds at most 14 steps. A route across town
// can be much longer, so retain it and submit it in short native walks.
bool PlanRoute(MapClass& map, int sx, int sy, int tx, int ty, Behavior& b) {
    const int start = sy*256+sx, goal = ty*256+tx;
    if (!b.search || b.search->start!=start) {
        PATH_t nearby = {};
        int remaining=Distance(sx,sy,tx,ty);
        if (remaining<=12 && map.PathFinding2(sx,sy,tx,ty,&nearby) && nearby.PathNum>1 &&
            nearby.PathX[nearby.PathNum-1]==tx && nearby.PathY[nearby.PathNum-1]==ty) {
            for (int i=nearby.PathNum-1;i>0;--i)
                b.route.push_back(nearby.PathY[i]*256+nearby.PathX[i]);
            b.search.reset();
            return true;
        }
        b.search.reset(new RouteSearch(start));
        b.search->open.push({-remaining,{-remaining,start}});
        b.search->cost[start]=0;
    }
    // This code runs under the GS object lock. Spread difficult paths over
    // multiple ticks, even when the destination is on an unreachable island.
    RouteSearch& search=*b.search;
    for (int expanded=0;expanded<192 && !search.open.empty();++expanded) {
        const RouteSearch::Node node=search.open.top();
        search.open.pop();
        const int from=node.second.second, x=from%256, y=from/256;
        if (from==goal) {
            for (int p=goal;p!=start;p=search.parent[p]) b.route.push_back(p);
            b.search.reset();
            return true;
        }
        if (-node.first!=search.cost[from]+Distance(x,y,tx,ty)) continue;
        for (int dy=-1; dy<=1; ++dy) for (int dx=-1; dx<=1; ++dx) {
            if ((!dx && !dy) || !Walkable(map,x+dx,y+dy)) continue;
            const int to=from+dy*256+dx, steps=search.cost[from]+1;
            if (search.cost[to]<=steps) continue;
            search.cost[to]=steps;
            search.parent[to]=from;
            const int remaining=Distance(x+dx,y+dy,tx,ty);
            search.open.push({-steps-remaining,{-remaining,to}});
        }
    }
    if (!search.open.empty()) return false;
    b.search.reset();
    return true;
}

void Walk(OBJECTSTRUCT& o, Behavior& b, int tx, int ty, int maxSteps, ULONGLONG now) {
    if (o.PathCount || o.m_SkillHarden || o.m_iSkillStunTime || now < b.nextRoute) return;
    if (Distance(o.X,o.Y,tx,ty)==0) return;
    const int end=ty*256+tx;
    if (b.routeMap!=o.MapNumber || end!=b.destination ||
        (!b.route.empty() && Distance(o.X,o.Y,b.route.back()%256,b.route.back()/256)!=1)) {
        b.search.reset();
        b.route.clear();
        b.routeMap=o.MapNumber; b.destination=end;
    }
    if (b.route.empty()) {
        if (Walkable(MapC[o.MapNumber],tx,ty) && !PlanRoute(MapC[o.MapNumber],o.X,o.Y,tx,ty,b)) return;
        if (b.route.empty()) {
            b.nextRoute=now+5000+rand()%1000;
            FakeOnline::Log("no path character=%s map=%d from=%d,%d to=%d,%d",o.Name,o.MapNumber,o.X,o.Y,tx,ty);
            return;
        }
    }
    PMSG_MOVE move={};
    move.X=o.X; move.Y=o.Y;
    int x=o.X, y=o.Y, direction=o.Dir, count=0;
    const int limit=(std::min)(8,(std::max)(1,maxSteps));
    while (!b.route.empty() && count<limit) {
        const int p=b.route.back(), nx=p%256, ny=p/256;
        if (!Walkable(MapC[o.MapNumber],nx,ny)) { b.route.clear(); break; }
        direction=GetPathPacketDirPos(nx-x,ny-y);
        ++count;
        if (count%2) move.Path[(count+1)/2]=static_cast<BYTE>(direction<<4);
        else move.Path[(count+1)/2]|=static_cast<BYTE>(direction);
        x=nx; y=ny; b.route.pop_back();
    }
    if (count) {
        move.Path[0]=static_cast<BYTE>((direction<<4)|count);
        PMoveProc(&move,o.m_Index);
        b.nextRoute=now+300;
    }
}

void ManageParty(OBJECTSTRUCT& o, Behavior& b, int mode, ULONGLONG now) {
    if (mode==1) o.m_Option|=1; else o.m_Option&=~1;
    if (o.m_IfState.use && o.m_IfState.type==2 && o.PartyTargetUser<0 && User(o.TargetNumber)) {
        OBJECTSTRUCT& sender=gObj[o.TargetNumber];
        if (sender.PartyTargetUser==o.m_Index && sender.TargetNumber==o.m_Index) {
            PMSG_PARTYREQUESTRESULT reply={};
            reply.NumberH=SET_NUMBERH(sender.m_Index); reply.NumberL=SET_NUMBERL(sender.m_Index);
            reply.Result=mode==1 && o.PartyNumber<0;
            CGPartyRequestResultRecv(&reply,o.m_Index);
        }
    }
    const int size=PartySize(o.PartyNumber);
    if (b.party!=o.PartyNumber || b.members!=size) {
        FakeOnline::Log("party character=%s party=%d members=%d",o.Name,o.PartyNumber,size);
        b.party=o.PartyNumber; b.members=size;
    }
    if (mode<2 || o.m_IfState.use || now<b.nextInvite || size>=MAX_USER_IN_PARTY) return;
    if (size && !gParty.Isleader(o.PartyNumber,o.m_Index,o.DBNumber)) return;
    b.nextInvite=now+2500;
    for (int i=0;i<MAX_VIEWPORT;++i) {
        const int pos=(b.inviteCursor+i)%MAX_VIEWPORT;
        const auto& v=o.VpPlayer2[pos];
        if (!v.state || v.type!=OBJ_USER || !User(v.number) || v.number==o.m_Index) continue;
        OBJECTSTRUCT& other=gObj[v.number];
        if (!Active(other) || other.MapNumber!=o.MapNumber || other.PartyNumber>=0 ||
            other.m_IfState.use || !(other.m_Option&1)) continue;
        const Config* bot=FakeOnline::ForPlayer(v.number);
        if ((mode==3 && !bot) || (bot && bot->partyMode!=1)) continue;
        b.inviteCursor=(pos+1)%MAX_VIEWPORT;
        PMSG_PARTYREQUEST req={};
        req.NumberH=SET_NUMBERH(v.number); req.NumberL=SET_NUMBERL(v.number);
        CGPartyRequestRecv(&req,o.m_Index);
        if (o.PartyTargetUser==v.number) {
            FakeOnline::Log("party invite from=%s to=%s",o.Name,other.Name);
            break;
        }
        return;
    }
}

int BuffSeconds(const OBJECTSTRUCT& target, int skill) {
    switch(skill) {
    case 16: return target.m_WizardSkillDefenseTime;
    case 27: return target.m_SkillDefenseTime;
    case 28: return target.m_SkillAttackTime;
    case 48: return target.m_SkillAddLifeTime;
    case 64: return target.SkillAddCriticalDamageTime;
    case 77: return target.m_iMuseElfInfinityArrowSkillTime;
    default: return -1;
    }
}
CMagicInf* Learned(OBJECTSTRUCT& o,int skill) {
    if (skill<=0 || skill>=MAX_SKILL) return NULL;
    CMagicInf* m=gObjGetMagicSearch(&o,static_cast<WORD>(skill));
    if (!m || MagicDamageC.SkillGetRequireClass(o.Class,o.ChangeUP,m->m_Skill)<1 ||
        !MagicDamageC.CheckStatus(m->m_Skill,o.GuildStatus) ||
        MagicDamageC.CheckKillCount(m->m_Skill,o.m_btKillCount)<0) return NULL;
    return m;
}
void Buff(OBJECTSTRUCT& o, Behavior& b, const Config& cfg, ULONGLONG now) {
    if (now<b.nextBuff) return;
    b.nextBuff=now+950;
    std::vector<int> recipients(1,o.m_Index);
    if (PartySize(o.PartyNumber)) {
        const PARTY_STRUCT& party=gParty.m_PartyS[o.PartyNumber];
        for (int n=0;n<MAX_USER_IN_PARTY;++n) {
            const int id=party.Number[n];
            if (!User(id) || id==o.m_Index) continue;
            const OBJECTSTRUCT& p=gObj[id];
            if (p.DBNumber==party.DbNumber[n] && p.PartyNumber==o.PartyNumber && Active(p) &&
                p.MapNumber==o.MapNumber && Distance(o.X,o.Y,p.X,p.Y)<=6) recipients.push_back(id);
        }
    }
    for (int k=0;k<3;++k) {
        const int skill=cfg.buffs[k];
        CMagicInf* m=Learned(o,skill);
        if (!m) continue;
        for (size_t j=0;j<recipients.size();++j) {
            OBJECTSTRUCT& p=gObj[recipients[j]];
            const int before=BuffSeconds(p,skill);
            if (before<0 || before>2 || (skill==77 && j!=0)) continue;
            if (gObjUseSkill.GetUseMana(o.m_Index,m)<0 || gObjUseSkill.GetUseBP(o.m_Index,m)<0) continue;
            const bool partyWide=(skill==48 || skill==64);
            std::vector<int> durations;
            if (partyWide) {
                for (int id : recipients) durations.push_back(BuffSeconds(gObj[id],skill));
            }
            gObjUseSkill.UseSkill(o.m_Index,partyWide?o.m_Index:p.m_Index,m);
            const int after=BuffSeconds(p,skill);
            if (after>before) {
                for (size_t n=0;n<recipients.size();++n) {
                    if (!partyWide && n!=j) continue;
                    const OBJECTSTRUCT& affected=gObj[recipients[n]];
                    const int seconds=BuffSeconds(affected,skill);
                    if (partyWide && seconds<=durations[n]) continue;
                    FakeOnline::Log("buff caster=%s target=%s skill=%d party=%d members=%d seconds=%d",
                        o.Name,affected.Name,skill,o.PartyNumber,PartySize(o.PartyNumber),seconds);
                }
                b.nextAttack=now+800;
                return;
            }
        }
    }
}

bool Monster(const OBJECTSTRUCT& m) {
    return m.Type==OBJ_MONSTER && m.Connected==PLAYER_PLAYING && m.Live && !m.DieRegen &&
        m.Life>0 && m.m_RecallMon<0 && !m.IsBot && !m.Teleport &&
        !(m.Class>=100 && m.Class<110) && m.Class!=523;
}
bool InReach(OBJECTSTRUCT& o, OBJECTSTRUCT& t, int range) {
    return t.MapNumber==o.MapNumber && gObjCalDistance(&o,&t)<=range &&
        MapC[o.MapNumber].CheckWall(o.X,o.Y,t.X,t.Y);
}
int Nearest(OBJECTSTRUCT& o, int range) {
    int result=-1, shortest=range+1;
    for (int i=0;i<MAX_VIEWPORT;++i) {
        const auto& v=o.VpPlayer2[i];
        if (!v.state || v.type!=OBJ_MONSTER || !OBJMAX_RANGE(v.number)) continue;
        OBJECTSTRUCT& t=gObj[v.number];
        if (!Monster(t) || !InReach(o,t,range) || gObjItsInSafeZone(t.m_Index)) continue;
        const int dist=gObjCalDistance(&o,&t);
        if (dist<shortest) { result=t.m_Index; shortest=dist; }
    }
    return result;
}
bool InArrowFan(const OBJECTSTRUCT& o, const OBJECTSTRUCT& aim, const OBJECTSTRUCT& t) {
    const int ax=aim.X-o.X, ay=aim.Y-o.Y, bx=t.X-o.X, by=t.Y-o.Y;
    const int dot=ax*bx+ay*by;
    return dot>=0 && abs(ax*by-ay*bx)<=dot;
}
void RecordAttack(const OBJECTSTRUCT& o, Behavior& b, const OBJECTSTRUCT& target,
                  int skill, float hpBefore, ULONGLONG now) {
    if (!Active(o) || target.Life >= hpBefore || now < b.nextAttackLog) return;
    if (PlayerHostSession::Active(o.m_Index)) {
        LogAddTD("[PlayerHosting] attack character=%s skill=%d target=%d damage=%.0f exp=%lu",
            o.Name, skill, target.m_Index, hpBefore - target.Life, o.Experience);
    } else {
        FakeOnline::Log("attack character=%s skill=%d target=%d damage=%.0f party=%d",
            o.Name, skill, target.m_Index, hpBefore - target.Life, o.PartyNumber);
    }
    b.nextAttackLog = now + 15000;
}

void Fight(OBJECTSTRUCT& o, Behavior& b, CMagicInf& spell,
           OBJECTSTRUCT& target, int reach, ULONGLONG now) {
    if (now<b.nextAttack || gObjUseSkill.GetUseMana(o.m_Index,&spell)<0 ||
        gObjUseSkill.GetUseBP(o.m_Index,&spell)<0) return;
    b.nextAttack=now+1000;
    const int skill=spell.m_Skill;
    const float hp=target.Life;
    int hits=0;
    if (skill==9 || skill==235 || skill==41) {
        const DWORD previous=o.UseMagicTime;
        int angle=gObjUseSkill.GetAngle(o.X,o.Y,target.X,target.Y);
        const BYTE heading=static_cast<BYTE>(angle*256/360);
        gObjUseSkill.UseSkill(o.m_Index,&spell,target.X,target.Y,heading,heading,target.m_Index);
        // Wheel resolves its area inside the native cast. Evil Spirit and Five Shot
        // normally receive a second message containing the client's hit targets.
        if (!Active(o) || o.UseMagicTime==previous || o.UseMagicNumber!=skill) return;
        if (skill!=41) {
            gObjAttack(&o,&target,&spell,FALSE,1,0,FALSE);
            hits=1;
            for (int i=0;i<MAX_VIEWPORT && hits<(skill==235?5:10);++i) {
                const auto& v=o.VpPlayer2[i];
                if (!v.state || v.type!=OBJ_MONSTER || v.number==target.m_Index || !OBJMAX_RANGE(v.number)) continue;
                OBJECTSTRUCT& t=gObj[v.number];
                if (!Monster(t) || !InReach(o,t,reach) || (skill==235 && !InArrowFan(o,target,t))) continue;
                gObjAttack(&o,&t,&spell,FALSE,1,0,FALSE);
                ++hits;
            }
        }
    } else {
        // Targeted casts include Fire Burst's immediate attack and native splash.
        gObjUseSkill.UseSkill(o.m_Index,target.m_Index,&spell);
    }
    RecordAttack(o, b, target, skill, hp, now);
}

bool Lootable(CMapItem& item) {
    if (item.IsExtItem() || item.IsSetItem()) return true;
    switch(item.m_Type) {
    case ITEMGET(12,15): case ITEMGET(14,13): case ITEMGET(14,14): case ITEMGET(14,16):
    case ITEMGET(14,22): case ITEMGET(14,31): case ITEMGET(14,41): case ITEMGET(14,42):
        return true;
    }
#if (CRYSTAL_EDITION==1)
    if (CJewel.IsJewel(item.m_Type)>=0) return true;
#endif
    return false;
}
void Loot(OBJECTSTRUCT& o, Behavior& b, ULONGLONG now, bool recordPickup = false) {
    if (now<b.nextLoot) return;
    b.nextLoot=now+1500;
    for (int scan=0;scan<MAX_MAPITEM;++scan) {
        int i=(b.lootCursor+scan)%MAX_MAPITEM;
        CMapItem& item=MapC[o.MapNumber].m_cItem[i];
        if (!item.live || item.Give || !item.IsItem() || item.m_QuestItem || Distance(o.X,o.Y,item.px,item.py)>2 ||
            !Lootable(item)) continue;
        PMSG_ITEMGETREQUEST req={};
        req.NumberH=SET_NUMBERH(i); req.NumberL=SET_NUMBERL(i);
        b.lootCursor=(i+1)%MAX_MAPITEM;
        const DWORD serial = item.m_Number;
        const int type = item.m_Type;
        CGItemGetRequest(&req,o.m_Index);
        if (recordPickup && (item.Give || !item.live)) {
            const int slots = ReadConfig.MAIN_INVENTORY_SIZE(o.m_Index, false);
            for (int slot = 0; slot < slots; ++slot) {
                const CItem& saved = o.pInventory[slot];
                if (saved.m_Type == type && saved.m_Number == serial) {
                    LogAddTD("[PlayerHosting] pickup character=%s item=%d serial=%lu slot=%d",
                        o.Name, type, serial, slot);
                    break;
                }
            }
        }
        return;
    }
}

bool Reset(OBJECTSTRUCT& o, Behavior& b, const Config& cfg, ULONGLONG now) {
#if (DSGN_RESET_SYSTEM==0 && PACK_EDITION>=2)
    if (!cfg.resetAuto || now<b.nextReset) return false;
    b.nextReset=now+30000;
    const bool master=gObjIsNewClass(&o) && ResetChar.Masters.Enabled;
    const ResetStruct& rule=master?ResetChar.Masters:ResetChar.Normal;
    if (!rule.Enabled || (master?o.MasterCharacterInfo->MasterLevel:o.Level)<rule.Level ||
        !o.PlayerExtraInfoReceived || !o.AccountExtraInfoReceived) return false;
    const int before=o.Resets;
    ResetChar.Start(&o);
    if (o.Resets!=before) {
        FakeOnline::Log("reset character=%s resets=%d",o.Name,o.Resets);
        FakeOnline::RestartAfterReset(o.m_Index);
        return true;
    }
#endif
    return false;
}
}

void FakeBehavior::Forget(int index) { players.erase(index); }

int FakeBehavior::SelectStationarySkill(int index, int requested) {
    if (!User(index)) return -1;
    OBJECTSTRUCT& o = gObj[index];
    // Prefer skills with a complete server-side cast/target implementation.
    static const int preferred[][6] = {
        {9, 4, 17}, {41, 43, 19, 20, 21, 22}, {235, 51}, {41, 9, 55, 4, 17},
        {61, 60}, {214, 4, 17}, {261, 260}
    };
    if (o.Class >= _countof(preferred)) return -1;
    if (requested == 0) return 0;
    for (int skill : preferred[o.Class]) {
        if (skill && (requested < 0 || requested == skill) && Learned(o, skill)) return skill;
    }
    return requested < 0 ? 0 : -1;
}

void FakeBehavior::TickStationary(int index, int skill, bool pickItem) {
    if (!User(index)) return;
    OBJECTSTRUCT& o = gObj[index];
    if (!Active(o) || !o.pInventory || o.m_IfState.use || o.pTransaction || o.PathCount ||
        o.m_iSkillStunTime || o.m_SkillHarden || gObjItsInSafeZone(index)) return;
    Behavior& state = players[index];
    const ULONGLONG now = GetTickCount64();
    if (pickItem) Loot(o, state, now, true);
    CMagicInf* spell = Learned(o, skill);
    if (spell && (gObjUseSkill.GetUseMana(index, spell) < 0 || gObjUseSkill.GetUseBP(index, spell) < 0))
        spell = NULL;
    int range = spell ? (std::max)(1, MagicDamageC.GetSkillDistance(spell->m_Skill)) : 1;
    if (!spell && o.Class == CLASS_ELF) {
        for (int hand = 0; hand < 2; ++hand) {
            const int type = o.pInventory[hand].m_Type;
            if (type >= ITEMGET(4,0) && type < ITEMGET(5,0) &&
                type != ITEMGET(4,7) && type != ITEMGET(4,15)) range = 5;
        }
    }
    const int target = Nearest(o, range);
    if (target < 0 || now < state.nextAttack) return;
    if (spell) {
        Fight(o, state, *spell, gObj[target], range, now);
    } else {
        state.nextAttack = now + 1000;
        if (!gObjUseSkill.SpeedHackCheck(index,0)) return;
        const float hp = gObj[target].Life;
        GCActionSend(&o, AT_ATTACK1, index, target);
        gObjAttack(&o, &gObj[target], NULL, FALSE, FALSE, 0, FALSE);
        RecordAttack(o, state, gObj[target], 0, hp, now);
    }
}
void FakeBehavior::OnAttacked(int victim, int attacker) {
    struct ObjectLock {
        ObjectLock() { EnterCriticalSection(&criti); }
        ~ObjectLock() { LeaveCriticalSection(&criti); }
    } lock;
    if (!User(victim) || !User(attacker) || victim==attacker) return;
    const Config* cfg=FakeOnline::ForPlayer(victim);
    if (!cfg || !cfg->pvpMode) return;
    Behavior& b=players[victim];
    b.attacker=attacker; b.attackerDb=gObj[attacker].DBNumber;
    b.pursuitUntil=GetTickCount64()+10000;
}

void FakeBehavior::Tick(int index,const Config& cfg) {
    if (!User(index)) return;
    OBJECTSTRUCT& o=gObj[index];
    Behavior& b=players[index];
    const ULONGLONG now=GetTickCount64();
    if (o.RegenOk==1) gObjMoveDataLoadingOK(index);
    if (!o.Live || o.DieRegen) {
        b.returning=true; b.attacker=-1; b.route.clear();
        return;
    }
    if (!Active(o) || !o.MasterCharacterInfo || !o.pInventory) return;
    if (cfg.gate!=b.gate) {
        short x=0,y=0,level=0; BYTE map=0,dir=0;
        if (cfg.gate<0 || cfg.gate>=MAX_GATES || gGateC.GetGate(cfg.gate,x,y,map,dir,level)<0) return;
        b.gate=cfg.gate; b.map=map; b.returning=true; b.route.clear();
    }
    if (cfg.x!=b.homeX || cfg.y!=b.homeY) {
        b.homeX=cfg.x; b.homeY=cfg.y; b.returning=true;
    }
    if (o.MapNumber!=b.map) {
        b.returning=true; b.attacker=-1;
        if (now>=b.nextGate && g_MapServerManager.CheckMapCanMove(b.map)) {
            b.nextGate=now+3000;
            if (gObjMoveGate(index,cfg.gate)) FakeOnline::Log("return gate character=%s gate=%d",o.Name,cfg.gate);
        }
        return;
    }
    ManageParty(o,b,cfg.partyMode,now);
    if (o.m_IfState.use || Reset(o,b,cfg,now)) return;
    if (cfg.returnMinutes>0 && now-b.lastHome>=static_cast<ULONGLONG>(cfg.returnMinutes)*60000)
        b.returning=true;
    if (b.returning) {
        if (o.X!=cfg.x || o.Y!=cfg.y) {
            Walk(o,b,cfg.x,cfg.y,8,now);
            return;
        }
        b.returning=false; b.lastHome=now; b.nextWander=now+5000+rand()%2500;
        FakeOnline::Log("at home character=%s map=%d x=%d y=%d",o.Name,o.MapNumber,o.X,o.Y);
    }
    Buff(o,b,cfg,now);
    if (cfg.pickItem) Loot(o,b,now);
    if (o.PathCount || o.m_iSkillStunTime || o.m_SkillHarden || gObjItsInSafeZone(index)) return;
    CMagicInf* spell=Learned(o,cfg.skill);
    if (b.lastSkill!=cfg.skill) {
        b.lastSkill=cfg.skill;
        if (!spell) FakeOnline::Log("attack skill unavailable character=%s skill=%d",o.Name,cfg.skill);
    }
    int target=-1;
    if (cfg.pvpMode && now<b.pursuitUntil && User(b.attacker)) {
        OBJECTSTRUCT& t=gObj[b.attacker];
        if (t.DBNumber==b.attackerDb && Active(t) && t.MapNumber==o.MapNumber &&
            (o.PartyNumber<0 || t.PartyNumber!=o.PartyNumber) && !gObjItsInSafeZone(t.m_Index) &&
            gclassObjAttack.PkCheck(&o,&t) && gclassObjAttack.CheckAttackArea(&o,&t)) target=t.m_Index;
    }
    if (target<0) {
        b.attacker=-1;
        target=Nearest(o,cfg.attackRange);
    }
    if (spell && target>=0) {
        OBJECTSTRUCT& t=gObj[target];
        const int range=MagicDamageC.GetSkillDistance(spell->m_Skill);
        const int reach=(std::min)(cfg.attackRange,(std::max)(1,range));
        if (InReach(o,t,reach)) Fight(o,b,*spell,t,reach,now);
        else Walk(o,b,t.X,t.Y,2,now);
    }
    if (b.attacker<0 && !o.PathCount && cfg.moveRange>0 && now>=b.nextWander) {
        const int steps=(std::min)(cfg.moveRange,8);
        b.nextWander=now+3500+rand()%2500;
        int tx=o.X+(rand()%(2*steps+1))-steps, ty=o.Y+(rand()%(2*steps+1))-steps;
        if (Walkable(MapC[o.MapNumber],tx,ty) && !(MapC[o.MapNumber].GetAttr(tx,ty)&1))
            Walk(o,b,tx,ty,steps,now);
    }
}
