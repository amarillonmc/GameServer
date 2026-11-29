#pragma once
#include "MuMsg.h"

// The existing group and post relays copy their fixed text field byte-for-byte.
// A normal message has a nonzero first byte. A catalog event starts with a NUL
// and carries a versioned ID and arguments, interpreted only by other servers.
struct NoticeRelay
{
    char tag[6];
    WORD id;
    int number;
    char name[20]; // the largest relayed string is a configured Swamp territory

    explicit NoticeRelay(int key = 0, int value = 0, const char *text = "");
    static bool Read(const char *field, size_t capacity, NoticeRelay& out);
    LocalizedNotice Format(BYTE type) const;
};

void SendMapCatalogNotice(int group, const NoticeRelay& message);
void SendPostCatalogNotice(const NoticeRelay& message);
