#include "stdafx.h"
#include "GremoryCase.h"
#include "GremoryWire.h"
#include "../BuiltinPlugins.h"
#include "../PluginWindow.h"
#include "DBSockMng.h"
#include "user.h"
#include "MuMsg.h"
#include "logproc.h"
#include <errno.h>

namespace GremoryCase {
using namespace GremoryWire;
namespace {
bool bloodCastle, accountWide;
int jewel, expiry;
const int jewelTypes[] = { ITEMGET(14,13), ITEMGET(14,14), ITEMGET(12,15), ITEMGET(14,16) };
const char* const english[] = { "Jewel of Bless", "Jewel of Soul", "Jewel of Chaos", "Jewel of Life" };
const char* const chinese[] = { u8"祝福宝石", u8"灵魂宝石", u8"玛雅之石", u8"生命宝石" };
DWORD lastRetry;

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
void Query(int index, Action action, unsigned int value, bool window, unsigned int requestId = 0) {
    if (!Player(index)) return;
    if (value == 0 || value > INT_MAX) return;
    Request p = MakeRequest(index, action, (int)value, window);
    p.windowRequestId = window ? requestId : 0;
    if (action == Claim) {
        LPOBJ obj = &gObj[index];
        if (obj->m_IfState.use || !obj->pInventoryMap || !obj->pInventory) {
            Tell(index, window, "Close trade, warehouse or NPC windows before claiming.", u8"请先关闭交易、仓库或 NPC 窗口再领取。", requestId);
            return;
        }
        p.slot = 0xFF;
        for (int n = 0; n < BagCells; ++n) {
            p.layout[n] = (unsigned short)obj->pInventory[BagStart+n].m_Type;
            if (p.slot == 0xFF && obj->pInventoryMap[n] == 0xFF && p.layout[n] == 0xFFFF)
                p.slot = (BYTE)(BagStart+n);
        }
        if (p.slot == 0xFF) {
            Tell(index, window, "Free one cell in the main backpack. The reward stays in the box.", u8"请在主背包留出一格，奖励仍保存在盒中。", requestId);
            return;
        }
    }
    if (!Send(p)) Tell(index, window, "Data server unavailable. Retry shortly.", u8"数据服务暂不可用，请稍后重试。", requestId);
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
void Tick() {
    const DWORD now = GetTickCount();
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
    if (!*arg || Number(arg,n)) Query(index,List,n,false);
    else if (!_strnicmp(arg,"claim ",6) && Number(arg+6,n)) Query(index,Claim,n,false);
    else Tell(index,false,"/gremory [page] | /gremory claim ID",u8"/gremory [页码] 或 /gremory claim 奖励编号");
    return true;
}
void OpenWindow(int index,unsigned int page,unsigned int requestId) { Query(index,List,page,true,requestId); }
void ClaimFromWindow(int index,unsigned int rewardId,unsigned int requestId) { Query(index,Claim,rewardId,true,requestId); }
bool SendCharacterRequest(const void* original, unsigned int length) {
    if (!BuiltinPlugins::IsEnabled(BuiltinPlugins::GremoryCaseId) || length > 253) return false;
    BYTE buffer[255];
    memcpy(buffer, original, length); buffer[1] = (BYTE)(length + 1); buffer[length] = LoginTag;
    cDBSMng.Send((char*)buffer, length+1);
    return true;
}
void Receive(const unsigned char* packet, int length) {
    if (length != LegacyReplySize && length != sizeof(Reply)) return;
    Reply r = {};
    memcpy(&r, packet, length);
    if (r.marker != 0xC1 || r.head != Head || r.length != length) return;
    if (r.count > PageSize || r.value <= 0 || r.account[10] || r.name[10]) return;
    if (r.action == Grant && r.result == Ok) {
        char path[MAX_PATH]; OutboxPath(path, r.value);
        if (!DeleteFileA(path)) return; // already acknowledged, no second notice
    }
    if (!Player(r.player) || strcmp(gObj[r.player].AccountID,r.account) || strcmp(gObj[r.player].Name,r.name)) return;
    if (r.action == Grant) {
        if (r.result == Ok) Tell(r.player,false,"Blood Castle reward in Gremory Case. Use /gremory.",u8"血色城堡奖励已存入预言之盒，输入 /gremory 查看。");
        return;
    }
    if (r.action == List && r.window) PluginWindow::Begin(r.player,PluginWindow::Rewards,r.value,r.more != 0,r.windowRequestId);
    if (r.result == Ok && r.action == List) {
        if (!r.count) Tell(r.player,r.window,"No rewards on this page.",u8"这一页没有可领取的奖励。",r.windowRequestId);
        for (int i=0;i<r.count;++i) {
            const Entry& e = r.entries[i];
            int type = 0;
            while (type < _countof(jewelTypes) && jewelTypes[type] != e.item) ++type;
            if (type == _countof(jewelTypes)) continue;
            char en[160], zh[180];
            sprintf_s(en,"#%d %s (%dh)%s",e.id,english[type],e.hours,e.queued?" - reserved":"");
            sprintf_s(zh,u8"#%d %s（%d 小时）%s",e.id,chinese[type],e.hours,e.queued?u8" 已预约":"");
            if (r.window) PluginWindow::Row(r.player,PluginWindow::Rewards,e.id,en,zh,r.windowRequestId);
            else Tell(r.player,false,en,zh);
        }
        if (!r.window && r.count) Tell(r.player,false,"/gremory claim ID | /gremory PAGE",u8"/gremory claim 编号 领取；/gremory 页码 翻页");
    } else if (r.result == Ok && r.action == Claim)
        Tell(r.player,r.window,"Reserved. Keep the backpack layout and reselect this character to receive.",u8"已预约，请保持主背包摆放，返回选角并重新进入本角色领取。",r.windowRequestId);
    else if (r.result == Missing) Tell(r.player,r.window,"Reward unavailable or expired.",u8"奖励已领取、已到期或不属于此角色。",r.windowRequestId);
    else if (r.result == AlreadyQueued) Tell(r.player,r.window,"A reward is reserved. Reselect this character first.",u8"已有预约奖励，请先返回选角并重新进入本角色。",r.windowRequestId);
    else Tell(r.player,r.window,"Reward service unavailable. Retry shortly.",u8"预言之盒暂不可用，请稍后重试。",r.windowRequestId);
    if (r.action == List && r.window) PluginWindow::End(r.player,PluginWindow::Rewards,r.windowRequestId);
}
}
