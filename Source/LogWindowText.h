#pragma once

#include <windows.h>
#include <string.h>

// The wire and game data use CP936 irrespective of the Windows display language.
template<size_t capacity>
int DecodeLogWindowLine(WCHAR (&line)[capacity], const char* message, int byteLength)
{
    int bytes = 0;
    for (size_t characters = 0; bytes < byteLength && characters < capacity - 1; ++characters)
    {
        const BYTE first = static_cast<BYTE>(message[bytes]);
        if (first >= 0x81 && first <= 0xfe)
        {
            if (bytes + 1 == byteLength)
                break;
            const BYTE trail = static_cast<BYTE>(message[bytes + 1]);
            if (trail >= 0x40 && trail != 0x7f && trail <= 0xfe)
                ++bytes;
        }
        ++bytes;
    }
    const int count = bytes ? MultiByteToWideChar(936, 0, message, bytes, line, int(capacity - 1)) : 0;
    line[count] = L'\0';
    return count;
}

inline HFONT CreateLogWindowFont()
{
    return CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, GB2312_CHARSET,
        OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
}

template<size_t rowCount, size_t capacity>
struct LogWindowBuffer
{
    struct Line
    {
        WCHAR text[capacity];
        int length;
        BYTE color;
    };

    void Add(CRITICAL_SECTION& lock, BYTE color, const char* message, int length)
    {
        Line line = {};
        line.length = DecodeLogWindowLine(line.text, message, length);
        line.color = color;
        EnterCriticalSection(&lock);
        newest = (newest + 1) % rowCount;
        rows[newest] = line;
        LeaveCriticalSection(&lock);
    }

    void Clear(CRITICAL_SECTION& lock)
    {
        EnterCriticalSection(&lock);
        memset(rows, 0, sizeof(rows));
        newest = 0;
        LeaveCriticalSection(&lock);
    }

    int Snapshot(CRITICAL_SECTION& lock, Line (&copy)[rowCount]) const
    {
        EnterCriticalSection(&lock);
        memcpy(copy, rows, sizeof(rows));
        const int index = newest;
        LeaveCriticalSection(&lock);
        return index;
    }

private:
    Line rows[rowCount];
    int newest;
};
