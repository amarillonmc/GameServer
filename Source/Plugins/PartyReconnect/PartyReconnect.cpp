#include "stdafx.h"
#include "PartyReconnect.h"
#include "Plugins/BuiltinPlugins.h"
#include "GameMain.h"
#include "protocol.h"
#include "giocp.h"
#include "ChaosCastle.h"
#include "IllusionTemple.h"

#include <iterator>
#include <list>

namespace
{
    typedef std::pair<std::string, std::string> CharacterKey;
    struct PendingParty
    {
        int partyNumber; // -1 when every member has disconnected
        unsigned long generation;
        std::map<CharacterKey, ULONGLONG> deadlines;
    };

    std::list<PendingParty> pending;
    DWORD windowMillis = 0;
    volatile LONG hasPending = 0;

    // Socket close and ordinary party packets already use this recursive IOCP lock.
    class PartyLock
    {
    public:
        PartyLock() { EnterCriticalSection(&criti); }
        ~PartyLock() { LeaveCriticalSection(&criti); }
    };

    bool IsCurrent(const PendingParty& group)
    {
        return gParty.IsParty(group.partyNumber) &&
            gParty.m_PartyS[group.partyNumber].Generation == group.generation;
    }

    bool IsEventTeamMap(int map)
    {
        return CC_MAP_RANGE(map) || IT_MAP_RANGE(static_cast<BYTE>(map));
    }

    bool DetachMember(int partyNumber, int playerIndex)
    {
        const int slot = gParty.Delete(partyNumber, playerIndex, gObj[playerIndex].DBNumber);
        if (slot < 0)
            return false;

        // The S6 client identifies the leader by slot zero.
        PARTY_STRUCT& party = gParty.m_PartyS[partyNumber];
        if (slot == 0 && party.Count > 0)
        {
            for (int i = 1; i < MAX_USER_IN_PARTY; ++i)
            {
                if (party.Number[i] >= 0)
                {
                    std::swap(party.Number[0], party.Number[i]);
                    std::swap(party.DbNumber[0], party.DbNumber[i]);
                    break;
                }
            }
        }
        return true;
    }

    void ExpireLocked(ULONGLONG now)
    {
        std::vector<int> leftParty;
        for (auto group = pending.begin(); group != pending.end();)
        {
            if (group->partyNumber >= 0 && !IsCurrent(*group))
            {
                group = pending.erase(group);
                continue;
            }

            for (auto it = group->deadlines.begin(); it != group->deadlines.end();)
            {
                if (now >= it->second)
                    it = group->deadlines.erase(it);
                else
                    ++it;
            }
            if (!group->deadlines.empty())
            {
                ++group;
                continue;
            }

            // A two-person party temporarily exists with just one online player.
            // Once its last return expires, give that player normal solo status.
            int party = group->partyNumber;
            if (gParty.GetCount(party) == 1)
            {
                int leader = gParty.m_PartyS[party].Number[0];
                if (leader >= OBJ_STARTUSERINDEX && leader < OBJMAX && gObj[leader].PartyNumber == party &&
                    DetachMember(party, leader))
                {
                    gObj[leader].PartyNumber = -1;
                    gObj[leader].PartyTargetUser = -1;
                    leftParty.push_back(leader);
                }
            }
            group = pending.erase(group);
        }
        InterlockedExchange(&hasPending, pending.empty() ? 0 : 1);
        // Sending can synchronously close a failed socket and reenter the plugin.
        for (int leader : leftParty)
            GCPartyDelUserSend(leader);
    }
}

bool PartyReconnect::Load(const char* settingsPath)
{
    const int seconds = GetPrivateProfileIntA("PartyReconnect", "ReconnectSeconds", 0, settingsPath);
    if (seconds < 1 || seconds > 86400)
        return false;
    windowMillis = static_cast<DWORD>(seconds) * 1000;
    return true;
}

bool PartyReconnect::OnDisconnect(int playerIndex)
{
    if (!BuiltinPlugins::IsEnabled(BuiltinPlugins::PartyReconnectId))
        return false;
    LPOBJ player = &gObj[playerIndex];
    if (player->m_socket != INVALID_SOCKET || player->CloseType != -1 || player->m_bMapSvrMoveQuit ||
        player->m_bMapSvrMoveReq || gDisconnect || IsEventTeamMap(player->MapNumber))
        return false;

    PartyLock lock;
    const ULONGLONG now = GetTickCount64();
    ExpireLocked(now);
    const int party = player->PartyNumber;
    if (!gParty.IsParty(party))
        return false;
    const unsigned long generation = gParty.m_PartyS[party].Generation;
    auto group = pending.begin();
    while (group != pending.end() && (group->partyNumber != party || group->generation != generation))
        ++group;
    if (gParty.GetCount(party) == 1 && group == pending.end())
        return false;
    if (!DetachMember(party, playerIndex))
        return false;

    if (group == pending.end())
    {
        pending.emplace_back();
        group = std::prev(pending.end());
        group->generation = generation;
    }
    group->partyNumber = gParty.IsParty(party) ? party : -1;
    group->deadlines[CharacterKey(player->AccountID, player->Name)] = now + windowMillis;
    InterlockedExchange(&hasPending, 1);
    player->PartyNumber = -1;
    player->PartyTargetUser = -1;
    if (gParty.IsParty(party))
        CGPartyListAll(party);
    return true;
}

void PartyReconnect::OnCharacterReady(int playerIndex)
{
    if (!BuiltinPlugins::IsEnabled(BuiltinPlugins::PartyReconnectId) ||
        !InterlockedCompareExchange(&hasPending, 0, 0))
        return;
    PartyLock lock;
    ExpireLocked(GetTickCount64());
    LPOBJ player = &gObj[playerIndex];
    if (player->Connected != PLAYER_PLAYING)
        return;

    const CharacterKey key(player->AccountID, player->Name);
    for (PendingParty& group : pending)
    {
        if (!group.deadlines.erase(key))
            continue;
        if (player->PartyNumber >= 0 || IsEventTeamMap(player->MapNumber))
            break;

        if (group.partyNumber < 0)
        {
            if (group.deadlines.empty())
                break; // Nobody else from this party can still return.
            group.partyNumber = gParty.Create(playerIndex, player->DBNumber, player->Level);
            if (group.partyNumber < 0)
                break;
            group.generation = gParty.m_PartyS[group.partyNumber].Generation;
        }
        else
        {
            const int leader = gParty.m_PartyS[group.partyNumber].Number[0];
            if (leader < OBJ_STARTUSERINDEX || leader >= OBJMAX || IsEventTeamMap(gObj[leader].MapNumber) ||
                gParty.Add(group.partyNumber, playerIndex, player->DBNumber, player->Level) < 0)
                break;
        }
        player->PartyNumber = group.partyNumber;
        CGPartyListAll(player->PartyNumber);
        break;
    }
    ExpireLocked(GetTickCount64());
}

void PartyReconnect::Expire()
{
    if (!BuiltinPlugins::IsEnabled(BuiltinPlugins::PartyReconnectId) ||
        !InterlockedCompareExchange(&hasPending, 0, 0))
        return;
    PartyLock lock;
    ExpireLocked(GetTickCount64());
}
