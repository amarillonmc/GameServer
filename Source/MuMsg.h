#pragma once

#include <stdarg.h>

#define MSGGET(x, y) ((x) * 256 + (y))

enum NoticeLanguage {
    NoticeLegacy = 0,
    NoticeEnglish = 1,
    NoticeChinese = 2
};

class CMsg
{
public:
    void DataFileLoad(char *filename);
    LPSTR Get(int id);
    int IndexOf(const char *original) const;
};

extern CMsg lMsg;
struct _GUILD_INFO_STRUCT;

void ResetNoticeLanguage(int index);
bool SupportsStatSnapshot(int index);
void ReceiveNoticeLanguage(int index, const BYTE *packet, int length);
void RequestNoticeLanguage(int index);

// One packet per negotiated language. Keeping these buffers on the caller's
// stack also allows this type to be used from the original Win32 SEH handlers.
class LocalizedNotice
{
public:
    LocalizedNotice(BYTE type, int id, ...);
    static LocalizedNotice FormatV(BYTE type, int id, va_list arguments);
    static LocalizedNotice FormatV(BYTE type, const char *format, va_list arguments);
    static LocalizedNotice FromText(BYTE type, const char *text);
    static LocalizedNotice FromTranslations(BYTE type, const char *english, const char *chineseUtf8);
    LocalizedNotice& SetStyle(BYTE count, WORD delay, DWORD color, BYTE speed);
    const char *TextFor(int index) const;
    bool LocalTextFor(int index, char *out, size_t capacity) const;
    void SendTo(int index) const;
    void SendAll() const;
    void SendMap(int map) const;
    void SendGuild(const _GUILD_INFO_STRUCT *guild) const;

private:
    struct Packet {
        BYTE marker, length, head, style, count, reserved;
        WORD delay;
        DWORD color;
        BYTE speed;
        char text[242]; // 255 - 13 header/style bytes, including the NUL.
    } packets[3];
    LocalizedNotice() {}
    void SetText(NoticeLanguage lane, BYTE type, const char *text, bool utf8);
};
