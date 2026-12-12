// Link the normal and siege server objects; no sockets or database are opened.
#include "stdafx.h"
#include "GameMain.h"
#include "Gate.h"
#include "LogProc.h"
#include "MapServerManager.h"
#include "MoveCommand.h"
#include "ObjBotWarper.h"
#include "protocol.h"
#include <fstream>
#include <stdexcept>

void gObjUserDieSave(LPOBJ);

namespace {
const int worlds[] = {91,92,95,96,100,110,112,113,114,116,117,118,119,120,121,122,124,125};
const char* ini = "..\\SCFData\\SCF_Common.ini";
char gates[] = "..\\Data\\Gate_Settings\\Gate.txt";
char moves[] = "..\\Data\\lang\\kor\\MoveReq(kor).txt";
// DataSend ignores non-socket slots. Keep this actor clear of the spawn range in use.
const int actor = OBJ_MAXMONSTER - 1;
void Quiet(char*, ...) {}
void QuietColor(BYTE, char*, ...) {}
void Color(BYTE, char* format, ...) {
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}
void Check(bool ok, const char* message, int id = 0) {
    if (!ok) throw std::runtime_error(std::string(message) + " (" + std::to_string(id) + ")");
}
void CheckPosition(int map, int x, int y) {
    Check(MapNumberCheck(map) && !(MapC[map].GetAttr(x, y) & 12), "blocked destination", map);
}
void CheckInvalidWorlds() {
    // This runs in the test output directory, before selecting the supplied data.
    char definitions[] =
        "507 0 124 0 0 0 0 0 0 0\n"
        "508 0 125 0 0 0 0 0 0 0\n"
        "509 0 126 0 0 0 0 0 0 0\n"
        "510 0 127 0 0 0 0 0 0 400\n"
        "511 0 127 254 255 255 255 0 0 400\n";
    gGateC.Load(definitions, sizeof(definitions)-1);
    Check(gGateC.GetLevel(511) == 400, "gate level truncated to a byte");
    std::string terrain("\0\xff\xff", 3);
    terrain += std::string(65536, 4);
    terrain.back() = 1;
    std::ofstream("sample.att", std::ios::binary) << terrain;
    std::ofstream("short.att", std::ios::binary) << terrain.substr(0, 100);
    std::ofstream("test.ini") <<
        "[Terrains]\nMap124=sample.att\nMap125=short.att\nMap126=sample.att\nMap127=sample.att\n"
        "[CustomWorlds]\nMap124=509\nMap125=508\nMap126=509\nMap127=511\n";
    gDirPath.SetFirstPath(".\\");
    LoadCustomWorlds(".\\test.ini");
    Check(!MapNumberCheck(124) && !MapNumberCheck(125) && !MapNumberCheck(126),
          "accepted wrong-map respawn, truncated terrain, or all-blocked spawn");
    short x, y, level;
    BYTE map, dir;
    Check(gGateC.GetGate(507, x, y, map, dir, level) == -1, "inactive world accepted");
    Check(gGateC.GetGate(510, x, y, map, dir, level) == -1, "blocked gate accepted");
    Check(gGateC.GetGate(511, x, y, map, dir, level) == 511 && map == 127 && x == 255 && y == 255,
          "single safe tile on last map and gate");
}
void Load(int normalCode) {
    gGameServerCode = GS_CASTLE ? 19 : normalCode;
    gDirPath.SetFirstPath("..\\Data\\");
    gGateC.Load(gates);
    Check(g_MapServerManager.LoadData("..\\Data\\MapServerInfo.dat") != FALSE, "map servers");
    LoadCustomWorlds(ini);
    for (int id = 0; id < FIRST_CUSTOM_MAP; ++id) {
        char key[8], path[128];
        wsprintf(key, "Map%02d", id);
        GetPrivateProfileString("Terrains", key, "..\\Data\\Terrains\\(null).att", path, sizeof(path), ini);
        Check(MapC[id].AttrLoad(gDirPath.GetNewPath(path)) != FALSE, "legacy terrain", id);
        MapC[id].thisMapNumber = id;
    }
    Check(!MapNumberCheck(-1) && !MapNumberCheck(82) && !MapNumberCheck(128), "unregistered map enabled");
    for (int id : worlds) {
        Check(MapNumberCheck(id) && MapC[id].m_attrbuf, "custom world missing", id);
        Check(!!g_MapServerManager.CheckMapCanMove(id) == !GS_CASTLE, "incorrect world ownership", id);
        Check(g_MapServerManager.CheckMoveMapSvr(actor, id, normalCode) == normalCode, "incorrect routing", id);
        for (int n = 0; n < 16; ++n) {
            auto& p = gObj[actor];
            p.MapNumber = id;
            p.X = p.Y = -1;
            gObjUserDieSave(&p);
            const RECT& rect = MapC[id].gRegenRect[id];
            Check(p.MapNumber == id && p.X >= rect.left && p.X <= rect.right &&
                  p.Y >= rect.top && p.Y <= rect.bottom, "incorrect respawn", id);
            CheckPosition(id, p.X, p.Y);
        }
    }
    printf("Registered %zu worlds. Routing and respawns passed.\n", _countof(worlds));
}
void CheckGates() {
    std::ifstream in(gates);
    std::string line;
    int total = 0;
    while (std::getline(in, line)) {
        int id, flag, source, sx, sy, ex, ey, target, heading, minimum;
        if (sscanf(line.c_str(), "%d%d%d%d%d%d%d%d%d%d", &id, &flag, &source, &sx, &sy,
                   &ex, &ey, &target, &heading, &minimum) != 10) continue;
        Check(gGateC.IsGate(id) && gGateC.GetLevel(id) == minimum, "incorrect gate or level", id);
        if (id < 345 || flag != 1) continue;
        short x, y, level;
        BYTE map, dir;
        Check(gGateC.GetGate(id, x, y, map, dir, level) == target, "unresolved portal", id);
        CheckPosition(map, x, y);
        RECT area = {sx, sy, ex, ey};
        auto& p = gObj[actor];
        p.MapNumber = source;
        Check(MapC[source].FindArrival(area, p.X, p.Y) != FALSE, "blocked portal entrance", id);
        Check(gGateC.IsInGate(actor, id) != FALSE, "portal cannot be entered", id);
        if (!GS_CASTLE) {
            PMSG_TELEPORT request = {};
            request.MoveNumber = id;
            p.RegenOk = 0;
            CGTeleportRecv(&request, actor);
            Check(p.MapNumber == map && p.RegenOk == 1, "portal request failed", id);
            CheckPosition(map, p.X, p.Y);
        }
        ++total;
    }
    Check(total >= 62, "missing portal definitions", total);
    printf("Checked %d portal links.\n", total);
}
void CheckMoves() {
    Check(gMoveCommand.Load(moves) && gMoveCommand.LoadMoveLevel("..\\Data\\Gate_Settings\\MoveLevel.txt"), "move tables");
    std::set<int> reached;
    std::ifstream in(moves);
    std::string line;
    while (std::getline(in, line)) {
        int index, cost, level, gate;
        if (sscanf(line.c_str(), "%d \"%*[^\"]\" \"%*[^\"]\" %d%d%d", &index, &cost, &level, &gate) != 4 ||
            gate < 345) continue;
        short x, y, requiredLevel;
        BYTE map, dir;
        Check(gGateC.GetGate(gate, x, y, map, dir, requiredLevel) >= 0, "missing M gate", index);
        if (map < FIRST_CUSTOM_MAP) continue;
        auto& p = gObj[actor];
        p.MapNumber = 0;
        p.RegenOk = 0;
        p.Money = cost;
        p.Level = level;
        PMSG_MWINDOW request = {};
        request.MoveNumber = index;
        CGMWindowRecv(&request, actor);
        Check(p.RegenOk == 1 && p.MapNumber == map && !p.Money, "M menu request failed", index);
        CheckPosition(p.MapNumber, p.X, p.Y);
        Check(gMoveCommand.GetMoveLevel(p.MapNumber, p.X, p.Y, p.Class) == level, "MoveLevel mismatch", index);
        reached.insert(p.MapNumber);
    }
    for (int id : worlds) Check(reached.count(id) == 1, "missing M entry", id);
    printf("Checked M moves to %zu worlds.\n", reached.size());
}
void CheckBots() {
    BotWarper.Read("..\\SCFData\\SCFBots\\SCF_BotWarper.txt");
    for (auto& bot : BotWarper.bot)
        if (bot.Warp_Map < FIRST_CUSTOM_MAP) bot.Enabled = false;
    BotWarper.MakeBot();
    std::set<int> reached;
    for (auto& bot : BotWarper.bot) {
        if (!bot.Enabled) continue;
        Check(bot.index >= 0 && gObj[bot.index].IsBot == 10, "missing bot", bot.Warp_Map);
        auto& p = gObj[actor];
        p.MapNumber = bot.Map;
        p.X = bot.X;
        p.Y = bot.Y;
        p.SkillRecallParty_Time = 0;
        p.Level = bot.MinLevel;
        CheckPosition(bot.Map, bot.X, bot.Y);
        PMSG_TRADE_REQUEST request = {};
        request.NumberH = bot.index >> 8;
        request.NumberL = bot.index & 255;
        p.m_PacketCheckTime = GetTickCount() - 500;
        CGTradeRequestSend(&request, actor);
        Check(p.SkillRecallParty_Time == 3 &&
              p.SkillRecallParty_MapNumber == bot.Warp_Map, "bot trade failed", bot.Warp_Map);
        for (int tick = 0; tick < 3; ++tick) gObjSkillUseProc(&p);
        Check(!p.SkillRecallParty_Time && p.MapNumber == bot.Warp_Map, "bot recall failed", bot.Warp_Map);
        CheckPosition(bot.Warp_Map, p.X, p.Y);
        reached.insert(p.MapNumber);
    }
    for (int id : worlds) Check(reached.count(id) == 1, "missing bot route", id);
    printf("Checked bot trades and recall destinations on %zu worlds.\n", reached.size());
}
void CheckSpawns() {
    gMSetBase.LoadSetBase("..\\Data\\Monsters\\MonsterSetBase.txt");
    int count = 0;
    std::set<int> npc, monster;
    for (int i = 0; i < gMSetBase.m_Count; ++i) {
        const auto& row = gMSetBase.m_Mp[i];
        if (row.m_MapNumber < FIRST_CUSTOM_MAP) continue;
        int slot = gObjAddMonster(row.m_MapNumber);
        Check(slot >= 0 && slot < actor && gObjSetPosMonster(slot, i), "monster position", i);
        Check(gObjSetMonster(slot, row.m_Type, "TestCustomWorlds") && gObj[slot].Live, "spawn failed", i);
        auto& obj = gObj[slot];
        CheckPosition(row.m_MapNumber, obj.X, obj.Y);
        if (obj.Type == OBJ_NPC) npc.insert(obj.MapNumber);
        if (obj.Type == OBJ_MONSTER) {
            Check(!(MapC[obj.MapNumber].GetAttr(obj.X, obj.Y) & 1), "monster in safe zone", i);
            monster.insert(obj.MapNumber);
        }
        ++count;
    }
    for (int id : worlds)
        Check(npc.count(id) && monster.count(id), "missing NPC or monster", id);
    printf("Spawned %d NPCs and monsters (%d total configured slots).\n", count, gMSetBase.m_Count);
}
}

int main(int argc, char** argv) {
    try {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        setvbuf(stdout, nullptr, _IONBF, 0);
        LogAdd = LogAddTD = Quiet;
        LogAddC = LogAddCTD = QuietColor;
        CheckInvalidWorlds();
        LogAddC = LogAddCTD = Color;
        Check(argc == 3 && SetCurrentDirectory(argv[1]), "expected GameServer directory and normal server code");
        srand(1);
        // The trade dispatcher takes the IOCP inventory lock even in an offline test.
        InitializeCriticalSection(&criti);
        gObjInit();
        auto& player = gObj[actor];
        player.Type = OBJ_USER;
        player.m_Index = actor;
        player.Connected = PLAYER_PLAYING;
        player.CloseCount = -1;
        player.CloseType = -1;
        player.m_Change = -1;
        player.Level = 400;
        player.Class = CLASS_KNIGHT;
        Load(atoi(argv[2]));
        CheckGates();
        if (!GS_CASTLE) {
            gMonsterHp = 100;
            gMAttr.LoadAttr("..\\Data\\Monsters\\Monster.txt");
            CheckMoves();
            CheckBots();
            CheckSpawns();
        }
        DeleteCriticalSection(&criti);
        return 0;
    } catch (const std::exception& e) {
        fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
