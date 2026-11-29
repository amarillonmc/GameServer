#include "stdafx.h"
#include "EventCalendar.h"
#include "../PluginWindow.h"
#include "../../GameMain.h"
#include "../../EventManagement.h"
#include "../../MapServerManager.h"
#include "../../BloodCastle.h"
#include "../../ChaosCastle.h"
#include "../../DevilSquare.h"
#include "../../IllusionTemple.h"
#include "../../BlueEvent.h"
#include "../../SkyEvent.h"
#include "../../BossAttack.h"
#include "../../HappyHour.h"
#include "../../HitAndUp.h"
#include "../../Raklion.h"
#include "../../MossShop.h"
#include "../../XMasEvent.h"
#include "../../GreenEvent.h"
#include "../../SwampEvent.h"
#include "../../SummerEvent.h"
#include "../../HalloweenEvent.h"
#include "../../SCFBotHidenSeek.h"
#include "../../GensCloseMap.h"
#include "../../RainItemEvent.h"
#include "../../ObjBotRacer.h"
#include "../../ObjTitanRank.h"
#include "../../ObjTitanLottery.h"
#include "../../ObjQaA.h"
#include <time.h>
#include <mutex>

namespace {
struct Name { const char* english; const char* chinese; };
struct Entry { time_t minute; Name name; };
struct CalendarPage {
    unsigned int number, total;
    std::vector<Entry> entries;
};

const Name invasions[] = {
    {"Red Dragon invasion", u8"红龙入侵"}, {"Underworld invasion", u8"地下军团入侵"},
    {"Golden invasion", u8"黄金部队入侵"}, {"White Wizard invasion", u8"白魔法师入侵"}
};
const Name ttEvents[] = {
    {"Blue Event", u8"蓝色活动"}, {"Sky Event", u8"天空活动"}, {"Boss Attack", u8"首领入侵"},
    {"Happy Hour", u8"欢乐时光"}, {"Hit and Up", u8"击杀升级活动"}, {"Raklion", u8"拉克利昂"},
    {"Moss Merchant", u8"摩斯商人"}, {"Christmas", u8"圣诞活动"}, {"Green Event", u8"绿色活动"},
    {"Swamp Event", u8"安宁池活动"}, {"Summer Event", u8"夏日活动"}, {"Halloween", u8"万圣节活动"},
    {"Hide and Seek", u8"躲猫猫"}, {"Gens map closure", u8"家族地图封锁"}, {"Item Rain", u8"掉宝雨"},
    {"Titan Ranking", u8"泰坦排行"}, {"Titan Lottery", u8"泰坦抽奖"}, {"Quiz", u8"问答活动"}
};
struct Settings {
    int days, pageSize;
    bool showInvasions, showCustom, showAdmissions;
};
Settings settings = {2,5,true,true,true};
std::mutex settingsMutex;

bool customEnabled(int kind)
{
    switch (kind) {
#if GS_CASTLE_NOEVENTS == 0
#if PACK_EDITION >= 1
    case 0: return BlueEvent.Enabled == TRUE;
    case 3: return HappyHour.Enabled == TRUE;
    case 8: return GreenEvent.Enabled == TRUE;
    case 10: return SummerEvent.Enabled == TRUE;
#endif
#if PACK_EDITION >= 2
    case 1: return SkyEvent.Enabled == TRUE;
    case 4: return HitAndUp.Enabled == TRUE;
    case 7: return XMasEvent.Enabled == TRUE;
    case 11: return HalloweenEvent.Enabled == TRUE;
#endif
#if PACK_EDITION >= 3
    case 2: return BossAttack.Enabled == TRUE;
#endif
    case 6: return MossShop.Enabled == TRUE;
#endif
    case 5: return Raklion.Enabled == TRUE && g_MapServerManager.CheckMapCanMove(MAP_INDEX_RAKLIONBOSS);
#if PACK_EDITION >= 3
#if GS_CASTLE == 1
    case 9: return g_Swamp.Enabled == TRUE && g_MapServerManager.CheckMapCanMove(MAP_INDEX_SWAMP);
#endif
    case 12: return BotHider.IsEnabled();
    case 13: return GensCloseMap.Enabled == TRUE;
    case 14: return RainItemEvent.posCount != 0;
    case 15: return ObjTitanRank.Enabled == TRUE;
    case 16: return ObjTitanLottery.Enabled == TRUE;
    case 17: return ObjQaA.Enabled == TRUE;
#endif
    default: return false;
    }
}

// Increment the civil date through noon, including days whose clocks change.
// A nonexistent local HH:MM is skipped, just as the GS's minute poll skips it.
void addOnDates(std::vector<Entry>& entries, const SCFEVENT_ID_TIME& row, Name name,
    const std::vector<tm>& dates, time_t now)
{
    if (row.m_iHour < 0 || row.m_iHour > 23 || row.m_iMinute < 0 || row.m_iMinute > 59) return;
    for (tm date : dates) {
        if (!row.MatchesDay(date.tm_mday,date.tm_wday)) continue;
        date.tm_hour = row.m_iHour;
        date.tm_min = row.m_iMinute;
        date.tm_isdst = -1;
        time_t when = mktime(&date);
        if (when >= now && date.tm_hour == row.m_iHour && date.tm_min == row.m_iMinute)
            entries.push_back({when,name});
    }
}

void addAdmissions(std::vector<Entry>& entries, int index, time_t now, time_t end)
{
    // These events have their own state machines and countdowns. Show only
    // the next known entrance on this GS rather than inventing recurrences.
    auto add = [&](int minutes, Name name) {
        time_t when = now + minutes * 60;
        if (minutes >= 0 && when < end) entries.push_back({when, name});
    };
#if GS_CASTLE_NOEVENTS == 0
    if (gDevilSquareEvent && g_MapServerManager.CheckMapCanMove(MAP_INDEX_DEVILSQUARE)) {
        auto state = g_DevilSquare.GetState();
        if (state == DevilSquare_OPEN)
            add(0, {"Devil Square - open", u8"恶魔广场 · 入场中"});
        else if (state == DevilSquare_CLOSE)
            add(g_DevilSquare.GetRemainTime(), {"Devil Square - admission", u8"恶魔广场 · 入场"});
    }
    if (g_bBloodCastle) {
        // The NPC prefers the highest matching bracket for free tickets.
        // Its level check is one-based; state and bridge data are zero-based.
        for (int level = MAX_BLOOD_CASTLE_LEVEL; level >= 1; --level) {
            if (g_BloodCastle.CheckEnterLevel(index,level) != 0) continue;
            const int room = level-1;
            if (g_MapServerManager.CheckMapCanMove(g_BloodCastle.m_BridgeData[room].m_iMapNumber)
                && g_BloodCastle.GetCurrentState(room) == BC_STATE_CLOSED) {
                if (g_BloodCastle.CheckCanEnter(room))
                    add(0, {"Blood Castle - open", u8"血色城堡 · 入场中"});
                else
                    add(g_BloodCastle.GetRemainTime(room), {"Blood Castle - admission", u8"血色城堡 · 入场"});
            }
            break;
        }
    }
    if (g_bChaosCastle) {
        int room = g_ChaosCastle.GetUserLevelToEnter(index);
        if (CC_FLOOR_RANGE(room) && g_MapServerManager.CheckMapCanMove(
            room == 6 ? MAP_INDEX_CHAOSCASTLE7 : MAP_INDEX_CHAOSCASTLE1 + room)
            && g_ChaosCastle.GetCurrentState(room) == CC_STATE_CLOSED) {
            if (g_ChaosCastle.CheckCanEnter(room))
                add(0, {"Chaos Castle - open", u8"赤色要塞 · 入场中"});
            else
                add(g_ChaosCastle.GetRemainTime(room), {"Chaos Castle - admission", u8"赤色要塞 · 入场"});
        }
    }
    if (IllusionTemple.Enabled && IllusionTemple.Time_Left > 0
        && g_MapServerManager.CheckMapCanMove(MAP_INDEX_ILLUSIONTEMPLE1))
        add(IllusionTemple.ReqRemainTime(), {"Illusion Temple - admission", u8"幻影寺院 · 入场"});
#endif
}

CalendarPage makePage(int index, unsigned int requested)
{
    Settings config;
    {
        std::lock_guard<std::mutex> lock(settingsMutex);
        config = settings;
    }
    time_t now = time(NULL);
    tm today = {};
    localtime_s(&today, &now);
    now -= today.tm_sec;
    std::vector<Entry> entries;
    std::vector<tm> dates;
    for (int offset = 0; offset < config.days; ++offset) {
        tm date = today;
        date.tm_mday += offset;
        date.tm_hour = 12;
        date.tm_min = date.tm_sec = 0;
        date.tm_isdst = -1;
        if (mktime(&date) != -1) dates.push_back(date);
    }
    std::vector<SCFEVENT_ID_TIME> officialRows, customRows;
    g_EventManager.CopySchedules(officialRows, customRows);
#if GS_CASTLE_NOEVENTS == 0
    if (config.showInvasions) {
        for (const auto& r : officialRows)
            if (r.m_eEventKind < _countof(invasions))
                addOnDates(entries,r,invasions[r.m_eEventKind],dates,now);
    }
#endif
    if (config.showCustom) {
        for (const auto& r : customRows)
            if (r.m_eEventKind < _countof(ttEvents) && customEnabled(r.m_eEventKind))
                addOnDates(entries,r,ttEvents[r.m_eEventKind],dates,now);
#if PACK_EDITION >= 3
        if (g_bSCFEventManagerOn && BotRacer.Enabled == TRUE && BotRacer.DayStart < BotRacer.DayEnd && BotRacer.DayEnd <= 6) {
            SCFEVENT_ID_TIME opening = {0,0,0,-1,-1,static_cast<char>(BotRacer.DayStart)};
            addOnDates(entries,opening,{"Race week - opens",u8"竞速周 · 开始"},dates,now);
        }
#endif
    }
    if (config.showAdmissions) {
        tm end = today;
        end.tm_mday += config.days;
        end.tm_hour = end.tm_min = end.tm_sec = 0;
        end.tm_isdst = -1;
        addAdmissions(entries, index, now, mktime(&end));
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.minute == b.minute ? strcmp(a.name.english,b.name.english) < 0 : a.minute < b.minute;
    });
    entries.erase(std::unique(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.minute == b.minute && strcmp(a.name.english,b.name.english) == 0;
    }), entries.end());
    CalendarPage page;
    const int pageSize = config.pageSize;
    page.total = (std::max)(1u, static_cast<unsigned int>((entries.size() + pageSize - 1) / pageSize));
    page.number = (std::min)((std::max)(1u, requested), page.total);
    size_t first = (page.number-1) * pageSize;
    page.entries.assign(entries.begin()+first, entries.begin()+(std::min)(first+pageSize, entries.size()));
    return page;
}

void showPage(int index, unsigned int requested, bool window, unsigned int requestId)
{
    CalendarPage page = makePage(index, requested);
    if (window) PluginWindow::Begin(index, PluginWindow::Calendar, page.number, page.number < page.total, requestId);
    auto row = [&](const char* english, const char* chinese) {
        if (window) PluginWindow::Row(index, PluginWindow::Calendar, 0, english, chinese, requestId);
        else LocalizedNotice::FromTranslations(1, english, chinese).SendTo(index);
    };
    char english[144], chinese[144];
    if (!window) {
        sprintf_s(english, "Calendar (server time) %u/%u  /calendar <page>", page.number, page.total);
        sprintf_s(chinese, u8"活动日历（服务器时间）%u/%u  /calendar 页码", page.number, page.total);
        row(english, chinese);
    }
    for (const auto& entry : page.entries) {
        tm local = {};
        localtime_s(&local, &entry.minute);
        char timestamp[24];
        strftime(timestamp, sizeof(timestamp), "%m-%d %H:%M", &local);
        sprintf_s(english, "%s  %s", timestamp, entry.name.english);
        sprintf_s(chinese, "%s  %s", timestamp, entry.name.chinese);
        row(english, chinese);
    }
    if (page.entries.empty())
        row("No scheduled events in this period on this server.", u8"当前服务器在这段时间内没有已排期的活动。");
    if (window) PluginWindow::End(index, PluginWindow::Calendar, requestId);
}
}

bool EventCalendar::Load(const char* path)
{
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return false;
    Settings config;
    config.days = GetPrivateProfileIntA("Calendar", "Days", 2, path);
    config.pageSize = GetPrivateProfileIntA("Calendar", "PageSize", 5, path);
    if (config.days < 1 || config.days > 7 || config.pageSize < 1 || config.pageSize > 8) return false;
    config.showInvasions = GetPrivateProfileIntA("Calendar", "ShowInvasions", 1, path) != 0;
    config.showCustom = GetPrivateProfileIntA("Calendar", "ShowTTEvents", 1, path) != 0;
    config.showAdmissions = GetPrivateProfileIntA("Calendar", "ShowCastleAdmissions", 1, path) != 0;
    std::lock_guard<std::mutex> lock(settingsMutex);
    settings = config;
    return true;
}

void EventCalendar::OpenWindow(int index, unsigned int page, unsigned int requestId)
{
    showPage(index, page, true, requestId);
}

bool EventCalendar::HandleCommand(int index, const char* text)
{
    const size_t length = sizeof("/calendar") - 1;
    if (_strnicmp(text, "/calendar", length) != 0 || (text[length] && text[length] != ' ')) return false;
    const char* arg = text + length;
    while (*arg == ' ') ++arg;
    unsigned int page = 1;
    if (*arg) {
        char* end = NULL;
        long parsed = strtol(arg, &end, 10);
        while (*end == ' ') ++end;
        if (*arg < '0' || *arg > '9' || *end || parsed < 1) {
            LocalizedNotice::FromTranslations(1, "Use /calendar or /calendar <page>.", u8"请输入 /calendar 或 /calendar 页码。").SendTo(index);
            return true;
        }
        page = static_cast<unsigned int>(parsed);
    }
    showPage(index, page, false, 0);
    return true;
}
