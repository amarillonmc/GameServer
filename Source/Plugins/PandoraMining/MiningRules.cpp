#include "stdafx.h"
#include "MiningRules.h"
#include <algorithm>
#include <climits>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>

namespace MiningRules {
namespace {
typedef std::vector<int> Row;
bool In(int n,int low,int high) { return n>=low && n<=high; }
bool Item(int group,int index) { return In(group,0,15) && In(index,0,511); }
bool Parse(const std::string& path, size_t columns, std::vector<Row>& rows,std::string& err) {
    std::ifstream file(path);
    if (!file) { err=path+" cannot be opened"; return false; }
    std::string line;
    for (unsigned int n=1; std::getline(file,line); ++n) {
        if (n==1 && line.compare(0,3,"\xEF\xBB\xBF")==0) line.erase(0,3);
        line.resize((std::min)(line.size(),(std::min)(line.find('#'),line.find("//"))));
        std::istringstream input(line);
        std::string token;
        if (!(input>>token)) continue;
        if (token=="end" || token=="END") break;
        Row row;
        do {
            std::istringstream number(token);
            int v; char extra;
            if (!(number>>v) || number.get(extra)) { err=path+":"+std::to_string(n)+" invalid integer"; return false; }
            row.push_back(v);
        } while(input>>token);
        if (row.size()!=columns) { err=path+":"+std::to_string(n)+" unexpected column count"; return false; }
        rows.push_back(row);
    }
    if (rows.empty() || file.bad()) { err=path+" is empty or unreadable"; return false; }
    return true;
}
bool IntSetting(const char* path,const char* key,int fallback,int low,int high,int& value) {
    char text[64];
    GetPrivateProfileStringA("PandoraMining",key,std::to_string(fallback).c_str(),text,sizeof(text),path);
    std::istringstream field(text);
    std::string extra;
    return (field>>value) && !(field>>extra) && In(value,low,high);
}
struct LessItem {
    bool operator()(const GremoryWire::RewardSpec& a,const GremoryWire::RewardSpec& b) const {
        return memcmp(&a,&b,sizeof(a))<0;
    }
};
int Bundle(const GremoryWire::RewardSpec& s) {
    GremoryWire::RewardSpec plain={};
    plain.item=s.item; plain.dur=s.dur;
    if (s.dur>1 || memcmp(&plain,&s,sizeof(s))) return -1;
    static const int raw[]={14*512+13,14*512+14,14*512+16,14*512+22,14*512+31,14*512+41,14*512+42,12*512+15,14*512+43,14*512+44};
    for (int i=0;i<10;++i) if (s.item==raw[i]) return 12*512+(i<2 ? 30+i : 134+i);
    return -1;
}
}
bool Read(const char* path,Config& output,std::string& error) {
    Config c={}; int safe=1,bundle=1;
    if (!IntSetting(path,"RequireSafeZone",1,0,1,safe) || !IntSetting(path,"AutoBundleJewels",1,0,1,bundle) ||
        !IntSetting(path,"Radius",3,1,5,c.radius) || !IntSetting(path,"ActionDelayMs",1500,100,60000,c.delayMs) ||
        !IntSetting(path,"IdleSeconds",60,5,3600,c.idleSeconds)) { error="settings.ini: invalid mining setting"; return false; }
    c.safeZone=safe!=0; c.bundle=bundle!=0;
    std::string dir=path; dir.resize(dir.find_last_of("/\\")+1);
    std::vector<Row> tools,nodes,stages,rewards;
    if (!Parse(dir+"Tools.txt",11,tools,error) || !Parse(dir+"Nodes.txt",9,nodes,error) ||
        !Parse(dir+"Stages.txt",9,stages,error) || !Parse(dir+"Rewards.txt",19,rewards,error)) return false;
    for (const Row& a:tools) {
        if (!Item(a[0],a[1]) || a[0]>5 || !In(a[2],0,15) || !In(a[3],0,1) || !In(a[4],0,1) || !In(a[5],0,7) ||
            !In(a[6],0,63) || !In(a[7],0,6) || !In(a[8],0,10000) || !In(a[9],0,1000) || a[10]<-1) {
            error="Tools.txt: invalid rule for "+std::to_string(a[0])+":"+std::to_string(a[1]); return false;
        }
        c.tools.push_back({512*a[0]+a[1],a[2],a[3],a[4],a[5],a[6],a[7],a[8],a[9],a[10]});
    }
    std::map<int,int> weights;
    for (const Row& a:rewards) {
        // ItemByteConvert16 discards these temporary event quest objects.
        if ((a[2]==14 && a[3]==64) || (a[2]==13 && a[3]==19 && In(a[4],0,2))) {
            error="Rewards.txt: TT cannot save event item "+std::to_string(a[2])+":"+std::to_string(a[3])+
                " level "+std::to_string(a[4])+" in pool "+std::to_string(a[0]); return false;
        }
        if (a[0]<0 || !In(a[1],1,1000000) || weights[a[0]]>INT_MAX-a[1] || !Item(a[2],a[3]) || (a[2]==15 && a[3]==511) ||
            !In(a[4],0,15) || !In(a[5],0,1) || !In(a[6],0,1) || !In(a[7],0,7) || !In(a[8],0,63) ||
            !In(a[9],0,15) || !In(a[10],0,15) || !In(a[11],0,255) || !In(a[17],0,3650) || !In(a[18],0,1) ||
            (a[17] && a[18])) { error="Rewards.txt: invalid prize in pool "+std::to_string(a[0]); return false; }
        GremoryWire::RewardSpec r={};
        r.item=(uint16_t)(a[2]*512+a[3]); r.level=(uint8_t)a[4]; r.skill=(uint8_t)a[5]; r.luck=(uint8_t)a[6]; r.opt=(uint8_t)a[7];
        r.excellent=(uint8_t)a[8]; r.ancient=(uint8_t)a[9]; r.joh=(uint8_t)a[10]; r.dur=(uint8_t)a[11];
        for (int j=0;j<5;++j) {
            if (!In(a[12+j],0,255)) { error="Rewards.txt: invalid socket"; return false; }
            // TT stores one-based socket codes. The client wire subtracts one
            // (0xFF no socket -> 0, 0xFE empty socket -> 0xFF, seed 0 -> 1).
            r.sockets[j]=(uint8_t)(a[12+j]+1);
        }
        r.days=(uint16_t)a[17]; r.forever=(uint8_t)a[18];
        weights[a[0]]+=a[1]; c.pools[a[0]].push_back({a[1],r});
    }
    for (const Row& a:stages) {
        if (a[0]<0 || !In(a[1],1,5) || static_cast<size_t>(a[1])!=c.stages[a[0]].size()+1 || !In(a[2],1,255) ||
            !In(a[3],0,10000) || !In(a[4],1,256) || !c.pools.count(a[5]) || !In(a[6],0,10000) ||
            !In(a[8],0,256) || (a[6]>0 && (!c.pools.count(a[7]) || !a[8])) || (!a[6] && a[8]!=0)) {
            error="Stages.txt: invalid vein/stage "+std::to_string(a[0])+"/"+std::to_string(a[1]); return false;
        }
        Stage s={a[2],a[3],a[4],a[5],a[6],a[7],a[8]};
        for (const Tool& t:c.tools) {
            if ((t.pool>=0 && !c.pools.count(t.pool)) || HarvestCount(s,t)+s.bonusDraws>256) {
                error="Tools.txt/Stages.txt: unknown override pool or yield above 256"; return false;
            }
        }
        c.stages[a[0]].push_back(s);
    }
    std::set<int> ids;
    std::set<std::pair<int,int>> locations;
    for (const Row& a:nodes) {
        if (a[0]<=0 || !ids.insert(a[0]).second || !In(a[1],0,255) || !In(a[2],0,255) || !In(a[3],0,255) ||
            !In(a[4],0,7) || !In(a[5],0,1023) || !c.stages.count(a[6]) || !In(a[7],0,2) || !In(a[8],1,86400)) {
            error="Nodes.txt: invalid site "+std::to_string(a[0]); return false;
        }
        for(int variant=0;variant<2;++variant) if (a[7]==2 || a[7]==variant) {
            const int pos=(a[1]*256+a[2])*256+a[3];
            if (!locations.insert(std::make_pair(variant,pos)).second) { error="Nodes.txt: duplicate mining position"; return false; }
        }
        c.sites.push_back({a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7],a[8]});
    }
    output=std::move(c); return true;
}
int Match(const Config& c,int id,int lv,int skill,int luck,int opt,int exc) {
    int count=0;
    for (int v=exc&63;v;v&=v-1) ++count;
    for(size_t i=0;i<c.tools.size();++i) {
        const Tool& t=c.tools[i];
        if (id==t.item && lv>=t.level && skill>=t.skill && luck>=t.luck && opt>=t.option &&
            (exc&t.excellent)==t.excellent && count>=t.excellentCount) return (int)i;
    }
    return -1;
}
int Chance(const Stage& s,const Tool& t) { return (std::min)(10000,s.chance+t.chanceBonus); }
int HarvestCount(const Stage& s,const Tool& t) { return s.yield*(100+t.yieldPercent)/100; }
std::vector<Award> Roll(const Config& c,const Stage& s,const Tool& t,Random random) {
    std::map<GremoryWire::RewardSpec,int,LessItem> counts;
    auto draw=[&](int pool,int times) {
        const auto& prizes=c.pools.at(pool);
        int total=0; for (const Prize& p:prizes) total+=p.weight;
        for (int i=0;i<times;++i) {
            int roll=(int)random(total);
            for (const Prize& p:prizes) {
                if (roll<p.weight) { ++counts[p.item]; break; }
                roll-=p.weight;
            }
        }
    };
    draw(t.pool>=0?t.pool:s.pool,HarvestCount(s,t));
    if (s.bonusChance && random(10000)<static_cast<unsigned int>(s.bonusChance)) draw(s.bonusPool,s.bonusDraws);
    std::map<GremoryWire::RewardSpec,int,LessItem> physical;
    for (const auto& pair:counts) {
        int n=pair.second,pack=c.bundle ? Bundle(pair.first) : -1;
        if (pack>=0 && !c.unavailableBundles.count(pack)) for (int level=2;level>=0;--level) {
            int size=(level+1)*10;
            if (n>=size) {
                GremoryWire::RewardSpec b={}; b.item=(uint16_t)pack; b.level=(uint8_t)level; b.dur=1;
                physical[b]+=n/size; n%=size;
            }
        }
        if (n) physical[pair.first]+=n;
    }
    std::vector<Award> out;
    for (const auto& a:physical) out.push_back({a.first,(unsigned short)a.second});
    return out;
}
}
