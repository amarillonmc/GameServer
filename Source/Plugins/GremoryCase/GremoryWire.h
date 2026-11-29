#pragma once
// TT internal GameServer / TitanLinkServer wire contract. Keep both copies identical.
#include <stdint.h>
#include <stddef.h>
namespace GremoryWire {
enum { Head = 0x76, LoginTag = 0x47, PageSize = 5, BagCells = 64, BagStart = 12 };
enum Action { Grant = 1, List = 2, Claim = 3 };
enum Result { Ok, Unavailable, Missing, AlreadyQueued, NoSpace };
#pragma pack(push,1)
struct Request {
    uint8_t marker, length, head, action;
    int16_t player;
    char account[11], name[11];
    int32_t value; // event item serial, list page, or reward ID
    uint16_t item;
    uint8_t days, slot, window, accountWide;
    uint16_t layout[BagCells]; // item origins in the base backpack; FFFF means no origin
    uint32_t windowRequestId;
};
struct Entry { int32_t id; uint16_t item; int16_t hours; uint8_t queued; };
struct Reply {
    uint8_t marker, length, head, action;
    int16_t player;
    char account[11], name[11];
    int32_t value;
    uint8_t result, count, more, window;
    Entry entries[PageSize];
    uint32_t windowRequestId;
};
#pragma pack(pop)
enum { LegacyRequestSize = offsetof(Request, windowRequestId), LegacyReplySize = offsetof(Reply, windowRequestId) };
static_assert(LegacyRequestSize == 166 && LegacyReplySize == 81, "Gremory legacy wire layout");
static_assert(sizeof(Request) == 170 && sizeof(Reply) == 85, "Gremory wire layout");
}
