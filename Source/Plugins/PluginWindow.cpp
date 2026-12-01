#include "stdafx.h"
#include "PluginWindow.h"
#include "BuiltinPlugins.h"
#include "EventCalendar/EventCalendar.h"
#include "GremoryCase/GremoryCase.h"
#include "PandoraMining/PandoraMining.h"
#include "user.h"
#include "giocp.h"
#include "protocol.h"
#include "../common/SetItemOption.h"

namespace PluginWindow {
namespace {
// The 1.04D adapter recognizes this versioned frame on the existing notice channel.
void Send(int index, Panel panel, BYTE kind, unsigned int value, BYTE flags, const char* text, unsigned int requestId) {
    const bool extended = requestId != 0 || kind == 5 || panel == Mining;
    BYTE packet[255] = {0xC1, 0, 0x0D, 0x7D, (BYTE)(extended ? 2 : 1), (BYTE)panel, kind, flags};
    memcpy(packet + 8, &value, sizeof(value));
    size_t header = 12;
    if (extended) {
        memcpy(packet + header, &requestId, sizeof(requestId));
        header += sizeof(requestId);
    }
    size_t size = strlen(text);
    if (size > sizeof(packet)-header-1) {
        size = sizeof(packet)-header-1;
        while (size && (static_cast<BYTE>(text[size]) & 0xC0) == 0x80) --size;
    }
    memcpy(packet+header, text, size);
    packet[1] = static_cast<BYTE>(header+size+1);
    DataSend(index, packet, packet[1]);
}
}

void Begin(int index, Panel panel, unsigned int page, bool hasNext, unsigned int requestId) {
    Send(index, panel, 1, page, hasNext, "", requestId);
}
void Row(int index, Panel panel, unsigned int id, const char* en, const char* zh, unsigned int requestId) {
    Send(index, panel, 2, id, false, LocalizedNotice::FromTranslations(1,en,zh).TextFor(index), requestId);
}
void End(int index, Panel panel, unsigned int requestId) { Send(index, panel, 3, 0, false, "", requestId); }
void Status(int index, Panel panel, const char* en, const char* zh, unsigned int requestId) {
    Send(index, panel, 4, 0, false, LocalizedNotice::FromTranslations(1,en,zh).TextFor(index), requestId);
}
void RewardDelivered(int index, unsigned int rewardId, unsigned int requestId) {
    Send(index, Rewards, requestId ? 4 : 5, rewardId, false,
        LocalizedNotice::FromTranslations(1, "Reward claimed.", u8"奖励已领取。").TextFor(index), requestId);
}
void RewardUnavailable(int index, unsigned int rewardId, unsigned int requestId) {
    Send(index, Rewards, requestId ? 4 : 5, rewardId, false,
        LocalizedNotice::FromTranslations(1, "Reward already claimed or expired.", u8"奖励已领取或已到期。").TextFor(index), requestId);
}

void MiningOffer(int index) { Send(index, Mining, 7, 0, 0, "", 0); }

void MiningState(int index, unsigned int revision, unsigned int stage, unsigned int maxStages,
    bool canSwing, bool canCollect, const char* en, const char* zh, unsigned int requestId) {
    if (!requestId || maxStages < 1 || maxStages > 5 || stage > maxStages) return;
    const BYTE flags = static_cast<BYTE>((maxStages << 5) | (stage << 2) |
        ((revision && stage && canCollect) ? 2 : 0) | ((revision && stage < maxStages && canSwing) ? 1 : 0));
    Send(index, Mining, 6, revision, flags, LocalizedNotice::FromTranslations(1,en,zh).TextFor(index), requestId);
}

void MiningSwing(int index, int oreIndex) {
    if (!OBJMAX_RANGE(index) || !OBJMAX_RANGE(oreIndex)) return;
    LPOBJ player = &gObj[index], ore = &gObj[oreIndex];
    if (player->Type != OBJ_USER || player->Connected != PLAYER_PLAYING || player->MapNumber != ore->MapNumber) return;
    // Same visual-only 0x18 layout as GCActionSend. Normal player attacks use
    // a separate server path for damage. Include the actor as well as viewers.
    BYTE dir = GetPathPacketDirPos(ore->X - player->X, ore->Y - player->Y);
    BYTE action[] = {0xC1, 9, 0x18, BYTE(index >> 8), BYTE(index), dir, AT_ATTACK1,
        BYTE(oreIndex >> 8), BYTE(oreIndex)};
    DataSend(index, action, sizeof(action));
    MsgSendV2(player, action, sizeof(action));
}

void Request(int index, const BYTE* packet, int length) {
    if (!OBJMAX_RANGE(index) || gObj[index].Type != OBJ_USER || gObj[index].Connected != PLAYER_PLAYING ||
        (length != 11 && length != 15) || packet[0] != 0xC1 || packet[1] != length || packet[2] != 0xF3 ||
        packet[3] != 0x7D || packet[4] != (length == 15 ? 2 : 1)) return;
    unsigned int requestId = 0;
    if (length == 15) {
        memcpy(&requestId, packet + 11, sizeof(requestId));
        if (!requestId) return;
    }
    Panel panel = static_cast<Panel>(packet[5]);
    unsigned int value;
    memcpy(&value, packet+7, sizeof(value));
    if (panel == Mining) {
        const unsigned int action = packet[6];
        if (!requestId || !((action == 1 && value == 1) || ((action == 3 || action == 4) && value))) return;
        if (BuiltinPlugins::IsEnabled(BuiltinPlugins::PandoraMiningId))
            PandoraMining::WindowRequest(index, action, value, requestId);
        else MiningState(index, 0, 0, 5, false, false, "Mining is disabled on this server.", u8"本服未开启采矿。", requestId);
        return;
    }
    if (panel != Rewards && panel != Calendar) return;
    if (!BuiltinPlugins::IsEnabled(panel == Rewards ? BuiltinPlugins::GremoryCaseId : BuiltinPlugins::EventCalendarId)) {
        Begin(index, panel, 1, false, requestId);
        Status(index, panel, "Disabled on this server.", u8"本服未开启此功能。", requestId);
        End(index, panel, requestId);
        return;
    }
    if (packet[6] == 1 && value >= 1 && value <= 10000) {
        if (panel == Rewards) GremoryCase::OpenWindow(index, value, requestId);
        else EventCalendar::OpenWindow(index, value, requestId);
    } else if (packet[6] == 2 && panel == Rewards && value) {
        GremoryCase::ClaimFromWindow(index, value, requestId);
    }
}
}
