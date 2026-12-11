#include "stdafx.h"
#include "Plugins/PlayerHosting/PlayerHostSession.h"
#include "GremoryCase.h"
#include "GremoryWire.h"
#include "../BuiltinPlugins.h"
#include "../PluginWindow.h"
#include "DBSockMng.h"
#include "user.h"
#include "MuMsg.h"
#include "logproc.h"
#include "DSProtocol.h"
#include "protocol.h"
#include "giocp.h"
#include "DSGN_ItemMover.h"
#include "MuItemShop.h"
#include <objbase.h>
#include <vector>
#include <memory>
#include <string>
#include <errno.h>

namespace GremoryCase {
InventorySaveLock::InventorySaveLock() { EnterCriticalSection(&criti); }
InventorySaveLock::~InventorySaveLock() { LeaveCriticalSection(&criti); }
using namespace GremoryWire;
namespace {
bool bloodCastle, accountWide;
int jewel, expiry;
const int jewelTypes[] = { ITEMGET(14,13), ITEMGET(14,14), ITEMGET(12,15), ITEMGET(14,16) };
const char* const english[] = { "Jewel of Bless", "Jewel of Soul", "Jewel of Chaos", "Jewel of Life" };
const char* const chinese[] = { u8"祝福宝石", u8"灵魂宝石", u8"玛雅之石", u8"生命宝石" };
DWORD lastRetry;
struct OnlineState {
    SaveTag tag;
    bool ready;
    bool legacyLayout;
    DWORD retry;
    int lastLookup;
    int castleWithdrawal;
    LookupRequest inspecting;
    std::unique_ptr<CItem> prepared;
};
OnlineState online[OBJMAX];
typedef InventorySaveLock Guard;
bool Same(const OnlineState& state, int index) {
    return state.ready && !strcmp(state.tag.account,gObj[index].AccountID) && !strcmp(state.tag.name,gObj[index].Name);
}

void Tell(int index, bool window, const char* en, const char* zh, unsigned int requestId = 0) {
    if (window) PluginWindow::Status(index, PluginWindow::Rewards, en, zh, requestId);
    else LocalizedNotice::FromTranslations(1, en, zh).SendTo(index);
}
bool Player(int index) {
    return OBJMAX_RANGE(index) && gObj[index].Type == OBJ_USER && gObj[index].Connected == PLAYER_PLAYING;
}
Request MakeRequest(int index, Action action, int value, bool window) {
    Request p = {};
    p.marker = 0xC1; p.length = sizeof(p); p.head = Head; p.action = action;
    p.player = (short)index; p.value = value; p.window = window;
    memcpy(p.account, gObj[index].AccountID, 10);
    memcpy(p.name, gObj[index].Name, 10);
    return p;
}
bool Send(Request& p) {
    // Uncorrelated commands and grants retain compatibility with older Link binaries.
    Request wire = p;
    wire.length = wire.windowRequestId ? sizeof(Request) : LegacyRequestSize;
    return cDBSMng.Send(reinterpret_cast<char*>(&wire), wire.length) != 0;
}
void OutboxPath(char (&path)[MAX_PATH], int serial) {
    sprintf_s(path, ".\\GremoryOutbox\\BC-%d.reward", serial);
}
// The journal is per GS working directory. A grant survives a Link outage and
// a server restart; the database acknowledges replays of the same quest serial.
bool Journal(const Request& p) {
    char path[MAX_PATH], temp[MAX_PATH];
    OutboxPath(path, p.value);
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) return true;
    sprintf_s(temp, "%s.%lu.tmp", path, GetCurrentThreadId());
    HANDLE f = CreateFileA(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    bool ok = WriteFile(f, &p, sizeof(p), &wrote, NULL) && wrote == sizeof(p) && FlushFileBuffers(f);
    CloseHandle(f);
    if (ok && MoveFileExA(temp, path, MOVEFILE_WRITE_THROUGH)) return true;
    bool exists = GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    DeleteFileA(temp);
    return exists;
}
void Status(int index, bool window, unsigned int requestId, int result, int id) {
    const char* en = "Reward service unavailable. Retry shortly.";
    const char* zh = u8"奖励服务暂不可用，请稍后重试。";
    if (result == Missing) {
        if (id > 0) PluginWindow::RewardUnavailable(index,id,requestId);
        if (window && id > 0) return;
        en = id ? "Reward already claimed or expired." : "You have no pending rewards.";
        zh = id ? u8"奖励已领取或已到期。" : u8"没有可领取的奖励。";
    } else if (result == NoSpace) {
        en = "Make enough room for this item in your backpack. The reward is kept.";
        zh = u8"背包没有能放下该物品的连续空格，奖励已保留。";
    } else if (result == WalletFull) {
        en = "Zen or VIP Money would exceed its limit. The reward is kept.";
        zh = u8"金币或 VIP 币将超出上限，整份奖励已保留。";
    } else if (result == InvalidReward) {
        en = "This reward cannot be delivered with the current item settings. It is kept.";
        zh = u8"当前物品设置无法发放这份奖励，奖励已保留。";
    }
    Tell(index,window,en,zh,requestId);
}
bool Busy(LPOBJ obj) {
    return obj->CloseType != -1 || obj->pTransaction || obj->m_bPShopOpen || obj->m_bPShopTransaction ||
        obj->m_bMapSvrMoveQuit || obj->m_IfState.use || !obj->pInventoryMap || !obj->pInventory;
}
void BusyNotice(int index,bool window,unsigned int requestId) {
    Tell(index,window,"Finish your trade, storage or NPC interaction before claiming.",
        u8"请先结束交易、仓库或 NPC 操作再领取。",requestId);
}
void Query(int index, Action action, unsigned int value, bool window, unsigned int requestId = 0) {
    if (!Player(index) || value > INT_MAX || (!value && action != Inspect)) return;
    Guard guard;
    OnlineState& state=online[index];
    if (!Same(state,index)) { Status(index,window,requestId,Unavailable,0); return; }
    if (action == Inspect) {
        if (state.tag.rewardId || state.inspecting.attempt) {
            // A retry of an exact claim moves the feedback to its newest window request.
            if (state.tag.rewardId && value && state.tag.rewardId == static_cast<int>(value)) {
                state.tag.window=window; state.tag.windowRequestId=requestId;
                GDUserItemSave(&gObj[index]);
            } else if (state.inspecting.attempt && value && state.inspecting.value == static_cast<int>(value)) {
                state.inspecting.window=window; state.inspecting.windowRequestId=requestId;
            } else Tell(index,window,"A reward claim is in progress.",u8"上一份奖励正在处理，请稍后再领。",requestId);
            return;
        }
        if (Busy(&gObj[index])) { BusyNotice(index,window,requestId); return; }
    }
    LookupRequest p={};
    p.marker=0xC1; p.length=sizeof(p); p.head=Head; p.action=action;
    p.player=static_cast<short>(index); p.session=state.tag.session; p.value=static_cast<int>(value);
    memcpy(p.account,state.tag.account,11); memcpy(p.name,state.tag.name,11);
    p.window=window; p.windowRequestId=requestId;
    if (state.lastLookup == INT_MAX) state.lastLookup=0;
    p.attempt=++state.lastLookup;
    if (action == Inspect) { state.inspecting=p; state.retry=GetTickCount(); }
    if (!cDBSMng.Send(reinterpret_cast<char*>(&p),sizeof(p))) {
        if (action == Inspect) state.inspecting.attempt=0;
        Status(index,window,requestId,Unavailable,0);
    }
}
bool PrepareItem(const RewardSpec& r,CItem& item,SaveTag& tag) {
    if (r.item >= MAX_ITEMS || !::IsItem(r.item) || r.level > 15 || r.luck > 1 || r.skill > 1 ||
        r.opt > 7 || r.joh > 15 || !ItemAttribute[r.item].Width || !ItemAttribute[r.item].Height) return false;
    tag.width=ItemAttribute[r.item].Width; tag.height=ItemAttribute[r.item].Height;
    item.m_Level=r.level;
    item.m_Durability=r.dur ? r.dur : ItemGetDurability(r.item,r.level,r.excellent,r.ancient);
    int johLevel=r.level < ReadConfig.JOHLevelMax ? r.level : ReadConfig.JOHLevelMax;
    item.m_JewelOfHarmonyOption=r.joh ? (r.joh<<4)|(johLevel&15) : 0;
    item.m_ItemSlot1=r.sockets[0]; item.m_ItemSlot2=r.sockets[1]; item.m_ItemSlot3=r.sockets[2];
    item.m_ItemSlot4=r.sockets[3]; item.m_ItemSlot5=r.sockets[4];
    const BYTE timeFlag=r.days ? static_cast<BYTE>(((r.item & 0x1E00)>>5)|2) : 0;
    item.Convert(r.item,r.skill,r.luck,r.opt,r.excellent,r.ancient,timeFlag,CURRENT_DB_VERSION);
    item.Value();
    ItemByteConvert16(tag.itemBytes,&item,1);
    const unsigned int encoded=tag.itemBytes[0] | ((tag.itemBytes[7]&0x80)<<1) | ((tag.itemBytes[9]&0xF0)<<5);
    return encoded == r.item && !(tag.itemBytes[0]==255 && (tag.itemBytes[7]&128) && (tag.itemBytes[9]&240)==240)
        && (!r.days || (tag.itemBytes[9]&2));
}
int FindSpace(LPOBJ obj,int end,int width,int height) {
    for (int slot=BagStart;slot<end;++slot) {
        int x=(slot-BagStart)%8,y=(slot-BagStart)/8;
        int rows=(end-BagStart)/8;
        // The base bag has eight rows. Extensions are distinct four-row pages.
        int pageEnd=y<8 ? 8 : 8+((y-8)/4+1)*4;
        if (x+width>8 || y+height>rows || y+height>pageEnd) continue;
        if (!obj->pInventory[slot].IsItem() && gObjInventoryRectCheck(obj->m_Index,x,y,width,height)==slot)
            return slot;
    }
    return -1;
}
bool MarkSpace(LPOBJ obj,const SaveTag& tag,BYTE from,BYTE to) {
    for (int y=0;y<tag.height;++y) for (int x=0;x<tag.width;++x)
        if (obj->pInventoryMap[tag.slot-BagStart+8*y+x]!=from) return false;
    for (int y=0;y<tag.height;++y) for (int x=0;x<tag.width;++x)
        obj->pInventoryMap[tag.slot-BagStart+8*y+x]=to;
    return true;
}
void StartDelivery(int index,const SharedEntry& entry,const LookupRequest& request) {
    LPOBJ obj=&gObj[index];
    OnlineState& state=online[index];
    bool window=request.window!=0;
    unsigned int req=request.windowRequestId;
    if (Busy(obj)) { BusyNotice(index,window,req); return; }
    const RewardSpec& r=entry.reward;
    if (r.zen<0 || r.vip<0 || (r.item==0xFFFF && !r.zen && !r.vip)) { Status(index,window,req,InvalidReward,0); return; }
    if (r.vip && (!obj->AccountExtraInfoReceived || state.tag.vipBase<0)) { Status(index,window,req,Unavailable,0); return; }
    if ((r.zen && static_cast<__int64>(obj->Money)+state.castleWithdrawal+r.zen>MAX_ZEN) ||
        (r.vip && static_cast<__int64>(obj->VipMoney)+r.vip>INT_MAX)) { Status(index,window,req,WalletFull,0); return; }
    SaveTag tag=state.tag;
    tag.reward=r; tag.width=tag.height=0; tag.slot=255;
    memset(tag.itemBytes,0,sizeof(tag.itemBytes));
    tag.bagEnd=ReadConfig.MAIN_INVENTORY_SIZE(index,false);
    std::unique_ptr<CItem> prepared;
    if (r.item!=0xFFFF) {
        prepared.reset(new CItem);
        if (!PrepareItem(r,*prepared,tag)) { Status(index,window,req,InvalidReward,0); return; }
        int slot=FindSpace(obj,tag.bagEnd,tag.width,tag.height);
        if (slot<0) { Status(index,window,req,NoSpace,0); return; }
        tag.slot=static_cast<BYTE>(slot);
        if (!MarkSpace(obj,tag,0xFF,0xFE)) { Status(index,window,req,NoSpace,0); return; }
    }
    tag.rewardId=entry.id; tag.attempt=request.attempt;
    tag.window=window; tag.windowRequestId=req;
    state.tag=tag; state.prepared=std::move(prepared); state.retry=GetTickCount();
    GDUserItemSave(obj);
}
std::string ItemNameUtf8(const char* name) {
    const int length=static_cast<int>(strnlen_s(name,sizeof(ItemAttribute[0].Name)));
    if (!length) return {};
    wchar_t wide[64];
    if (MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,length,wide,_countof(wide))) return std::string(name,length);
    // TT item(Kor).txt normally uses the install's ANSI code page.
    int count=MultiByteToWideChar(CP_ACP,MB_ERR_INVALID_CHARS,name,length,wide,_countof(wide));
    char utf8[192];
    int bytes=count ? WideCharToMultiByte(CP_UTF8,0,wide,count,utf8,sizeof(utf8),NULL,NULL) : 0;
    if (bytes) return std::string(utf8,bytes);
    std::string ascii;
    for (int i=0;i<length;++i) if (name[i]>=32 && name[i]<127) ascii+=name[i];
    while (!ascii.empty() && ascii.back()==' ') ascii.pop_back();
    return ascii;
}
void ShowRow(const LookupRequest& request,const SharedEntry& row) {
    const RewardSpec& r=row.reward;
    char id[24];
    sprintf_s(id,"#%d",row.id);
    std::string en=id,zh=id;
    if (r.item!=0xFFFF) {
        std::string name=r.item<MAX_ITEMS && ::IsItem(r.item) ? ItemNameUtf8(ItemAttribute[r.item].Name) : "";
        if (name.empty()) name="Item "+std::to_string(r.item/512)+":"+std::to_string(r.item%512);
        std::string translated=name;
        for (int j=0;j<_countof(jewelTypes);++j)
            if (jewelTypes[j]==r.item) { name=english[j]; translated=chinese[j]; break; }
        en+=" "; en+=name; zh+=" "; zh+=translated;
        if (r.level) { std::string level=" +"+std::to_string(r.level); en+=level; zh+=level; }
        if (r.days) { en+=" ("+std::to_string(r.days)+"d item)"; zh+=u8"（物品 "+std::to_string(r.days)+u8" 天）"; }
    }
    if (r.zen) { en+=" +"+std::to_string(r.zen)+" Zen"; zh+=" +"+std::to_string(r.zen)+u8" 金币"; }
    if (r.vip) { en+=" +"+std::to_string(r.vip)+" VIP Money"; zh+=" +"+std::to_string(r.vip)+u8" VIP 币"; }
    if (row.hours>=0) { en+=" | "+std::to_string(row.hours)+"h to claim"; zh+=u8" | 领取剩余 "+std::to_string(row.hours)+u8" 小时"; }
    if (request.window) PluginWindow::Row(request.player,PluginWindow::Rewards,row.id,en.c_str(),zh.c_str(),request.windowRequestId);
    else Tell(request.player,false,en.c_str(),zh.c_str());
}
bool Number(const char* text, unsigned int& value) {
    if (*text < '0' || *text > '9') return false;
    char* end;
    errno = 0;
    unsigned long n = strtoul(text, &end, 10);
    if (*end || errno == ERANGE || !n || n > INT_MAX) return false;
    value = (unsigned int)n;
    return true;
}
}

bool Load(const char* path) {
    bloodCastle = GetPrivateProfileIntA("GremoryCase","BloodCastleReward",1,path) != 0;
    accountWide = GetPrivateProfileIntA("GremoryCase","AccountWide",0,path) != 0;
    jewel = GetPrivateProfileIntA("GremoryCase","RewardJewel",0,path);
    expiry = GetPrivateProfileIntA("GremoryCase","ExpireDays",7,path);
    if (jewel < 0 || jewel >= _countof(jewelTypes) || expiry < 1 || expiry > 90) return false;
    if (CreateDirectoryA(".\\GremoryOutbox",NULL)) return true;
    DWORD attrs = GetFileAttributesA(".\\GremoryOutbox");
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}
void BloodCastleWinner(int index, int serial) {
    if (!BuiltinPlugins::IsEnabled(BuiltinPlugins::GremoryCaseId) || !bloodCastle || !Player(index) || serial <= 0) return;
    Request p = MakeRequest(index, Grant, serial, false);
    p.item = (WORD)jewelTypes[jewel]; p.days = (BYTE)expiry; p.accountWide = accountWide;
    if (ItemAttribute[p.item].Width != 1 || ItemAttribute[p.item].Height != 1 || !Journal(p)) {
        LogAddTD("[Gremory] Cannot queue Blood Castle serial %d for [%s][%s]",serial,p.account,p.name);
        return;
    }
    Send(p);
}
void TickClaims() {
    const DWORD now = GetTickCount();
    {
        Guard guard;
        for (int index=OBJ_STARTUSERINDEX;index<OBJMAX;++index) {
            OnlineState& s=online[index];
            if (!Player(index) || !Same(s,index)) continue;
            if (s.inspecting.attempt && now-s.retry>=10000) {
                Status(index,s.inspecting.window!=0,s.inspecting.windowRequestId,Unavailable,0);
                s.inspecting.attempt=0;
            }
            if (s.tag.rewardId && now-s.retry>=3000) {
                s.retry=now; GDUserItemSave(&gObj[index]);
            }
        }
    }
}
void Tick() {
    const DWORD now=GetTickCount();
    if (now - lastRetry < 30000) return;
    lastRetry = now;
    WIN32_FIND_DATAA file;
    HANDLE search = FindFirstFileA(".\\GremoryOutbox\\BC-*.reward", &file);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        char path[MAX_PATH];
        sprintf_s(path, ".\\GremoryOutbox\\%s", file.cFileName);
        HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) continue;
        Request p = {}; DWORD read = 0;
        bool ok = file.nFileSizeHigh == 0 && (file.nFileSizeLow == LegacyRequestSize || file.nFileSizeLow == sizeof(p))
            && ReadFile(f, &p, sizeof(p), &read, NULL) && read == file.nFileSizeLow;
        CloseHandle(f);
        if (ok && p.marker == 0xC1 && p.length == read && p.head == Head && p.action == Grant && p.value > 0) {
            p.window = 0;
            p.windowRequestId = 0;
            Send(p);
        }
    } while(FindNextFileA(search, &file));
    FindClose(search);
}
bool HandleCommand(int index,const char* text) {
    if (_strnicmp(text, "/gremory", 8) || (text[8] && text[8]!=' ')) return false;
    const char* arg = text+8;
    while (*arg==' ') ++arg;
    unsigned int n = 1;
    if (!*arg || Number(arg,n)) Query(index,SharedList,n,false);
    else if (!_strnicmp(arg,"claim ",6) && Number(arg+6,n)) Query(index,Inspect,n,false);
    else Tell(index,false,"/gremory [page] | /gremory claim ID",u8"/gremory [页码] 或 /gremory claim 奖励编号");
    return true;
}
void OpenWindow(int index,unsigned int page,unsigned int requestId) { Query(index,SharedList,page,true,requestId); }
void ClaimFromWindow(int index,unsigned int rewardId,unsigned int requestId) { Query(index,Inspect,rewardId,true,requestId); }
void ClaimFromBot(int index) { Query(index,Inspect,0,false); }
bool SendCharacterRequest(int index,const void* original, unsigned int length) {
    if (!OBJMAX_RANGE(index) || length+sizeof(Session)>255) return false;
    Guard guard;
    OnlineState& state=online[index]; state=OnlineState();
    state.tag.vipBase=gObj[index].AccountExtraInfoReceived ? gObj[index].VipMoney : -1;
    GUID key;
    if (FAILED(CoCreateGuid(&key))) return false;
    state.tag.session.magic=LoginTag; memcpy(state.tag.session.key,&key,sizeof(key));
    state.tag.player=(short)index; memcpy(state.tag.account,gObj[index].AccountID,10);
    BYTE buffer[255];
    memcpy(buffer, original, length); buffer[1]=(BYTE)(length+sizeof(Session));
    memcpy(buffer+length,&state.tag.session,sizeof(Session));
    cDBSMng.Send((char*)buffer,buffer[1]);
    return true;
}
bool IsClaimPending(int index) {
    Guard guard;
    return OBJMAX_RANGE(index) && online[index].tag.rewardId && Same(online[index],index);
}
bool FitsReservedWallet(int index,long long zenBalance,long long vipBalance) {
    Guard guard;
    if (!OBJMAX_RANGE(index) || !Same(online[index],index)) return true;
    const OnlineState& s=online[index];
    const int zen=s.tag.rewardId ? s.tag.reward.zen : 0;
    const int vip=s.tag.rewardId ? s.tag.reward.vip : 0;
    return (!(zen || s.castleWithdrawal) || zenBalance+zen+s.castleWithdrawal<=MAX_ZEN) &&
        (!vip || vipBalance+vip<=INT_MAX);
}
int CreditZen(int index,long long amount) {
    Guard guard;
    if (!OBJMAX_RANGE(index)) return 0;
    OnlineState& s=online[index];
    long long room=static_cast<long long>(MAX_ZEN)-gObj[index].Money;
    if (Same(s,index)) room-=s.castleWithdrawal+(s.tag.rewardId ? static_cast<long long>(s.tag.reward.zen) : 0);
    if (room<0) room=0;
    int credit=static_cast<int>(amount>room ? room : amount);
    gObj[index].Money+=credit;
    return credit;
}
bool StartCastleWithdrawal(int index,int amount) {
    Guard guard;
    if (!OBJMAX_RANGE(index) || amount<=0) return false;
    OnlineState& s=online[index];
    long long balance=static_cast<long long>(gObj[index].Money)+s.castleWithdrawal+amount+
        (s.tag.rewardId ? s.tag.reward.zen : 0);
    if (balance>MAX_ZEN) return false;
    s.castleWithdrawal+=amount;
    return true;
}
void EndCastleWithdrawal(int index,int amount) {
    Guard guard;
    if (OBJMAX_RANGE(index) && amount>0 && online[index].castleWithdrawal>=amount)
        online[index].castleWithdrawal-=amount;
}
static int SendTaggedSave(int index,const void* original,unsigned int length,bool account) {
    Guard guard;
    const char* bytes=static_cast<const char*>(original);
    if (PlayerHostSession::BlockSave(index)) return account ? FALSE : TRUE;
    if (!OBJMAX_RANGE(index) || !Same(online[index],index))
        return account ? cDBSMng.Send((char*)bytes,length) : PlayerHostSession::SendInventorySave(index,bytes,length);
    SaveTag& tag=online[index].tag;
    ++tag.sequence;
    tag.zen=static_cast<int>(gObj[index].Money); tag.vip=gObj[index].VipMoney;
    std::vector<char> packet(length+sizeof(tag));
    memcpy(packet.data(),bytes,length); memcpy(packet.data()+length,&tag,sizeof(tag));
    if (account) packet[1]=static_cast<char>(packet.size());
    else { packet[1]=(char)(packet.size()>>8); packet[2]=(char)packet.size(); }
    return account ? cDBSMng.Send(packet.data(),(int)packet.size()) :
        PlayerHostSession::SendInventorySave(index,packet.data(),(int)packet.size());
}
int SendInventorySave(int index,const void* bytes,unsigned int length) { return SendTaggedSave(index,bytes,length,false); }
int SendAccountSave(int index,const void* bytes,unsigned int length) {
    if (length+sizeof(SaveTag)>255) return 0;
    return SendTaggedSave(index,bytes,length,true);
}
void AccountBalanceLoaded(int index,int balance) {
    Guard guard;
    if (OBJMAX_RANGE(index) && online[index].tag.session.magic==LoginTag &&
        !strcmp(online[index].tag.account,gObj[index].AccountID) && online[index].tag.vipBase<0)
        online[index].tag.vipBase=balance;
}
bool NeedsFullClaimSave(int index) {
    Guard guard;
    return OBJMAX_RANGE(index) && online[index].legacyLayout && online[index].tag.rewardId && Same(online[index],index);
}
void Receive(const unsigned char* packet,int length) {
    if (!packet || length<4 || packet[0]!=0xC1 || packet[1]!=length || packet[2]!=Head) return;
    if (length==sizeof(LookupReply) && (packet[3]==SharedList || packet[3]==Inspect)) {
        LookupReply reply; memcpy(&reply,packet,sizeof(reply));
        const LookupRequest& p=reply.request;
        int index=p.player;
        if (!Player(index) || p.name[10] || p.account[10] || reply.count>PageSize) return;
        Guard guard;
        OnlineState& s=online[index];
        if (!Same(s,index) || memcmp(&s.tag.session,&p.session,sizeof(Session)) || strcmp(s.tag.account,p.account) ||
            strcmp(s.tag.name,p.name) || p.value<0) return;
        if (p.action==Inspect) {
            if (!s.inspecting.attempt || s.inspecting.attempt!=p.attempt || s.inspecting.value!=p.value) return;
            LookupRequest owner=s.inspecting; s.inspecting.attempt=0;
            if (reply.result!=Ok) Status(index,owner.window!=0,owner.windowRequestId,reply.result,p.value);
            else if (reply.count!=1 || reply.entries[0].id<=0 || (p.value && p.value!=reply.entries[0].id))
                Status(index,owner.window!=0,owner.windowRequestId,Unavailable,0);
            else StartDelivery(index,reply.entries[0],owner);
            return;
        }
        if (!p.value) return;
        if (p.window) PluginWindow::Begin(index,PluginWindow::Rewards,p.value,reply.more!=0,p.windowRequestId);
        if (reply.result!=Ok) Status(index,p.window!=0,p.windowRequestId,reply.result,0);
        else if (!reply.count) Tell(index,p.window!=0,"No rewards on this page.",u8"这一页没有可领取的奖励。",p.windowRequestId);
        else {
            for (int i=0;i<reply.count;++i) if (reply.entries[i].id>0) ShowRow(p,reply.entries[i]);
            if (!p.window) Tell(index,false,"/gremory claim ID | /gremory PAGE",u8"/gremory claim 编号 领取；/gremory 页码 翻页");
        }
        if (p.window) PluginWindow::End(index,PluginWindow::Rewards,p.windowRequestId);
        return;
    }
    if (length==sizeof(OnlineReply) && (packet[3]==OnlineClaim || packet[3]==SessionReady)) {
        OnlineReply r; memcpy(&r,packet,sizeof(r));
        int index=r.tag.player;
        if (!OBJMAX_RANGE(index) || r.tag.account[10] || r.name[10]) return;
        Guard guard;
        OnlineState& s=online[index];
        SaveTag& tag=s.tag;
        if (memcmp(&tag.session,&r.tag.session,sizeof(Session)) || strcmp(tag.account,r.tag.account)) return;
        if (r.action==SessionReady) {
            if (r.result==Ok) {
                memcpy(tag.name,r.name,sizeof(tag.name)); s.ready=true;
#if (DSGN_ITEM_DBMOVE == 1)
                s.legacyLayout=r.item<DS_Mover.highestDBNumber;
#else
                s.legacyLayout=r.item<3;
#endif
            }
            return;
        }
        if (!Player(index) || !Same(s,index) || strcmp(tag.name,r.name) || !tag.rewardId || tag.rewardId!=r.tag.rewardId ||
            tag.attempt!=r.tag.attempt || tag.slot!=r.tag.slot) return;
        if (r.result==Unavailable) return; // Retain the rectangle and retry the same transaction after an ambiguous commit.
        LPOBJ obj=&gObj[index];
        const bool window=tag.window!=0;
        const int id=tag.rewardId;
        const unsigned int req=tag.windowRequestId;
        if (r.result!=Ok) {
            if (s.prepared) MarkSpace(obj,tag,0xFE,0xFF);
            tag.rewardId=0; s.prepared.reset();
            Status(index,window,req,r.result,id);
            return;
        }
        if (r.item!=tag.reward.item || r.zenAdded!=tag.reward.zen || r.vipAdded!=tag.reward.vip) return;
        if (s.prepared) {
            const int slot=tag.slot;
            const BYTE* bytes=r.itemBytes;
            const DWORD serial=(static_cast<DWORD>(bytes[3])<<24)|(static_cast<DWORD>(bytes[4])<<16)|
                (static_cast<DWORD>(bytes[5])<<8)|bytes[6];
            if (!serial || serial!=static_cast<DWORD>(r.serial) || memcmp(tag.itemBytes,bytes,3) ||
                memcmp(tag.itemBytes+7,bytes+7,9) || obj->pInventory[slot].IsItem() ||
                !MarkSpace(obj,tag,0xFE,0xFF)) return;
            s.prepared->m_Number=serial;
            if (gObjInventoryInsertItemPos(index,*s.prepared,slot,0)!=slot) {
                MarkSpace(obj,tag,0xFF,0xFE); return;
            }
            GCInventoryItemOneSend(index,slot);
            if (tag.reward.days) MuItemShop.ItemSendTime(index,slot);
        }
        if (r.zenAdded) {
            obj->Money+=r.zenAdded;
            GCMoneySend(index,obj->Money);
        }
        if (r.vipAdded) {
            obj->VipMoney+=r.vipAdded;
            obj->AccountExtraInfoModified=1;
        }
        tag.rewardId=0; s.prepared.reset(); s.legacyLayout=false;
        LogAddTD("[Reward] [%s][%s] claimed #%d: item=%u serial=%u Zen=%d VipMoney=%d",
            tag.account,tag.name,id,r.item,static_cast<DWORD>(r.serial),r.zenAdded,r.vipAdded);
        if (!window) Tell(index,false,"Reward claimed.",u8"奖励已领取。");
        PluginWindow::RewardDelivered(index,id,req);
        return;
    }
    if ((length!=LegacyReplySize && length!=sizeof(Reply)) || packet[3]!=Grant) return;
    Reply r={}; memcpy(&r,packet,length);
    if (r.result!=Ok || r.value<=0 || r.account[10] || r.name[10]) return;
    char path[MAX_PATH]; OutboxPath(path,r.value);
    if (!DeleteFileA(path)) return;
    if (Player(r.player) && !strcmp(gObj[r.player].AccountID,r.account) && !strcmp(gObj[r.player].Name,r.name))
        Tell(r.player,false,"Blood Castle reward in Gremory Case. Use /gremory.",u8"血色城堡奖励已存入预言之盒，输入 /gremory 查看。");
}
}
