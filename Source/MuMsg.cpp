#include "stdafx.h"
#include "MuMsg.h"
#include "NoticeRelay.h"
#include "TNotice.h"
#include "user.h"
#include "giocp.h"
#include "logproc.h"
#include <atomic>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>

CMsg lMsg;

namespace {
struct Entry {
    const char *legacy;
    std::string english, chinese;
};

struct Catalog {
    std::map<int, Entry> byId;
};

// Several old subsystems cache LPSTR returned by Get(). Intern by (ID, text)
// so that these addresses stay valid even across a live configuration reload.
std::set<std::pair<int, std::string> > stableStrings;
std::map<const char *, int> knownPointers;
std::mutex loadMutex;
std::shared_ptr<const Catalog> activeCatalog(new Catalog);
volatile LONG connectionLanguage[OBJMAX] = {};
const LONG StatSnapshotCapability = 0x100;
char emptyText[] = "";

std::string toUtf8(const char *s, UINT page)
{
    if (!s || !*s) return "";
    int length = MultiByteToWideChar(page, 0, s, -1, NULL, 0);
    if (!length) return "";
    std::wstring wide(length, L'\0');
    MultiByteToWideChar(page, 0, s, -1, &wide[0], length);
    int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), length - 1, NULL, 0, NULL, NULL);
    std::string result(bytes, '\0');
    if (bytes) WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), length - 1, &result[0], bytes, NULL, NULL);
    return result;
}

// Message.txt uses ordinary integer, character and string substitutions.
// Bound widths, reject unsupported directives and never reinterpret a rendered
// message or player-provided string as a format.
bool conversion(const std::string& text, size_t start, size_t& end, char& kind)
{
    end = start + 1;
    if (end >= text.size()) return false;
    if (text[end] == '%') { kind = '%'; ++end; return true; }
    if (text[end] == '-') ++end;
    size_t digits = end;
    while (end < text.size() && text[end] >= '0' && text[end] <= '9') ++end;
    if (end - digits > 2 || end == text.size()) return false;
    kind = text[end++];
    return strchr("diuoxXcs", kind) != NULL;
}

bool signature(const std::string& text, std::string& result)
{
    size_t cursor = 0;
    while ((cursor = text.find('%', cursor)) != std::string::npos) {
        char kind;
        size_t end;
        if (!conversion(text, cursor, end, kind)) return false;
        if (kind != '%') result += kind;
        cursor = end;
    }
    return true;
}

bool loadFile(const std::string& path, std::map<int, std::string>& rows, bool utf8)
{
    std::ifstream input(path.c_str(), std::ios::binary);
    if (!input) return false;
    std::string line;
    for (unsigned int n = 1; std::getline(input, line); ++n) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (n == 1 && line.compare(0, 3, "\xef\xbb\xbf") == 0) line.erase(0, 3);
        size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] == '#' || line.compare(first, 2, "//") == 0) continue;
        std::istringstream fields(line);
        int group, number;
        if (!(fields >> group >> number) || group < 0 || group > 127 || number < 0 || number > 255 ||
            MSGGET(group,number) >= 32767 || line.find('\0') != std::string::npos) {
            LogAddTD("[Message] Invalid key at %s:%u", path.c_str(), n);
            return false;
        }
        std::string value;
        std::getline(fields, value);
        const size_t pos = value.find_first_not_of(" \t");
        if (pos != std::string::npos) value.erase(0, pos);
        else value.clear();
        if (utf8 && !value.empty() &&
            !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), (int)value.size(), NULL, 0)) {
            LogAddTD("[Message] Invalid UTF-8 at %s:%u", path.c_str(), n);
            return false;
        }
        if (!rows.insert(std::make_pair(MSGGET(group, number), value)).second) {
            LogAddTD("[Message] Duplicate key at %s:%u", path.c_str(), n);
            return false;
        }
    }
    return !input.bad();
}

bool overlay(Catalog& catalog, const std::string& path, NoticeLanguage lane)
{
    std::map<int, std::string> rows;
    if (!loadFile(path, rows, true)) return false;
    for (const auto& row : rows) {
        auto existing = catalog.byId.find(row.first);
        std::string expected, supplied;
        if (existing == catalog.byId.end() || row.second.empty() ||
            !signature(existing->second.legacy, expected) ||
            !signature(row.second, supplied) || expected != supplied) {
            LogAddTD("[Message] Skipping mismatched translation %d/%d in %s", row.first / 256,
                     row.first % 256, path.c_str());
            continue;
        }
        if (lane == NoticeEnglish) existing->second.english = row.second;
        else existing->second.chinese = row.second;
    }
    return true;
}

NoticeLanguage sessionLanguage(int index)
{
    if (index < OBJ_STARTUSERINDEX || index >= OBJMAX) return NoticeLegacy;
    return static_cast<NoticeLanguage>(InterlockedCompareExchange(&connectionLanguage[index], 0, 0) & 0xFF);
}

const char *entryText(const Entry& entry, NoticeLanguage lane)
{
    if (lane == NoticeLegacy) return entry.legacy;
    return lane == NoticeChinese && !entry.chinese.empty() ? entry.chinese.c_str() : entry.english.c_str();
}

std::string render(const Catalog& catalog, const Entry& row, NoticeLanguage lane, va_list arguments)
{
    const std::string format(entryText(row,lane));
    std::string out;
    size_t start = 0, pct;
    while ((pct = format.find('%', start)) != std::string::npos) {
        out.append(format, start, pct - start);
        size_t end;
        char kind;
        if (!conversion(format, pct, end, kind)) {
            // Preserve unsupported text without consuming an argument.
            out.append(format, pct, std::string::npos);
            return out;
        }
        const std::string spec = format.substr(pct, end - pct);
        char number[128];
        if (kind == '%') out.push_back('%');
        else if (kind == 's') {
            const char *arg = va_arg(arguments, const char *);
            if (!arg) arg = "";
            auto nested = catalog.byId.find(lMsg.IndexOf(arg));
            const std::string value = nested != catalog.byId.end()
                ? entryText(nested->second, lane)
                : lane == NoticeLegacy ? std::string(arg) : toUtf8(arg,936);
            const int width = abs(atoi(spec.c_str()+1));
            size_t padding = width > (int)value.size() ? width - value.size() : 0;
            if (spec.find('-') == std::string::npos) out.append(padding, ' ');
            out += value;
            if (spec.find('-') != std::string::npos) out.append(padding, ' ');
        } else {
            if (kind == 'd' || kind == 'i' || kind == 'c')
                sprintf_s(number, sizeof(number), spec.c_str(), va_arg(arguments, int));
            else sprintf_s(number, sizeof(number), spec.c_str(), va_arg(arguments, unsigned int));
            out += number;
        }
        start = end;
    }
    out.append(format, start, std::string::npos);
    return out;
}

size_t prefixBytes(const char *text, size_t capacity, bool utf8)
{
    const size_t length = strlen(text);
    if (length <= capacity) return length;
    if (utf8) {
        while (capacity && (BYTE(text[capacity]) & 0xC0) == 0x80) --capacity;
        return capacity;
    }
    size_t pos = 0;
    while (pos < capacity) {
        size_t next = pos + (IsDBCSLeadByteEx(936, BYTE(text[pos])) ? 2 : 1);
        if (next > capacity) break;
        pos = next;
    }
    return pos;
}
} // namespace

void CMsg::DataFileLoad(char *filename)
{
    std::lock_guard<std::mutex> lock(loadMutex);
    std::map<int,std::string> rows;
    if (!filename || !loadFile(filename, rows, false) || rows.empty()) {
        LogAddTD("[Message] Unable to load %s; retaining previous catalog.", filename ? filename : "");
        return;
    }
    auto next = std::make_shared<Catalog>();
    for (const auto& row : rows) {
        const char *value = stableStrings.insert(row).first->second.c_str();
        knownPointers[value] = row.first;
        next->byId[row.first] = Entry{value, toUtf8(value,1252), ""};
    }
    std::string directory(filename);
    size_t slash = directory.find_last_of("\\/");
    directory = slash == std::string::npos ? "" : directory.substr(0, slash+1);
    overlay(*next, directory+"Message_eng.txt", NoticeEnglish);
    if (!overlay(*next, directory+"Message_chn.txt", NoticeChinese))
        LogAddTD("[Message] No usable Chinese catalog. English fallback is active.");
    std::shared_ptr<const Catalog> published = next;
    std::atomic_store(&activeCatalog, published);
}

LPSTR CMsg::Get(int id)
{
    auto current = std::atomic_load(&activeCatalog);
    auto it = current->byId.find(id);
    return it == current->byId.end() ? emptyText : const_cast<char*>(it->second.legacy);
}

int CMsg::IndexOf(const char *original) const
{
    std::lock_guard<std::mutex> lock(loadMutex);
    auto found = knownPointers.find(original);
    return found == knownPointers.end() ? -1 : found->second;
}

void ResetNoticeLanguage(int index)
{
    if (index >= OBJ_STARTUSERINDEX && index < OBJMAX)
        InterlockedExchange(&connectionLanguage[index], NoticeLegacy);
}

bool SupportsStatSnapshot(int index)
{
    return index >= OBJ_STARTUSERINDEX && index < OBJMAX &&
        (InterlockedCompareExchange(&connectionLanguage[index], 0, 0) & StatSnapshotCapability) != 0;
}

void ReceiveNoticeLanguage(int index, const BYTE *packet, int length)
{
    if (index < OBJ_STARTUSERINDEX || index >= OBJMAX || gObj[index].Type != OBJ_USER ||
        gObj[index].Connected < PLAYER_LOGGED || length != 6 || packet[0] != 0xC1 ||
        packet[1] != 6 || packet[2] != 0xF3 || (packet[3] != 0 && packet[3] != 0x7E) ||
        (packet[4] != 1 && !(packet[4] == 2 && packet[3] == 0x7E)) ||
        (packet[5] != NoticeEnglish && packet[5] != NoticeChinese)) return;
    const LONG flags = packet[5] | (packet[4] == 2 ? StatSnapshotCapability : 0);
    if ((InterlockedExchange(&connectionLanguage[index], flags) & 0xFF) != packet[5])
        LogAddTD("[Message] Connection %d selected %s", index, packet[5] == NoticeChinese ? "Chn" : "Eng");
    if (packet[3] == 0) RequestNoticeLanguage(index);
}

void RequestNoticeLanguage(int index)
{
    BYTE query[14] = {0xC1, 14, 0x0D, 0x7E, 2};
    DataSend(index, query, sizeof(query));
}

void LocalizedNotice::SetText(NoticeLanguage lane, BYTE type, const char *text, bool utf8)
{
    static_assert(offsetof(Packet,text)==offsetof(PMSG_NOTICE,Notice), "0D notice field offset");
    Packet& packet = packets[lane];
    memset(&packet, 0, sizeof(packet));
    packet.marker = 0xC1;
    packet.head = 0x0D;
    packet.style = type | (utf8 ? 0x80 : 0);
    size_t length = prefixBytes(text, sizeof(packet.text)-1, utf8);
    memcpy(packet.text, text, length);
    packet.length = (BYTE)(offsetof(Packet,text) + length + 1);
}

LocalizedNotice LocalizedNotice::FormatV(BYTE type, int id, va_list args)
{
    LocalizedNotice notice;
    auto current = std::atomic_load(&activeCatalog);
    auto it = current->byId.find(id);
    for (int i=NoticeLegacy; i<=NoticeChinese; ++i) {
        NoticeLanguage lane = (NoticeLanguage)i;
        std::string text;
        if (it != current->byId.end()) {
            va_list copy;
            va_copy(copy,args);
            text = render(*current, it->second, lane, copy);
            va_end(copy);
        }
        notice.SetText(lane, type, text.c_str(), lane != NoticeLegacy);
    }
    return notice;
}

LocalizedNotice LocalizedNotice::FormatV(BYTE type, const char *format, va_list args)
{
    int id = lMsg.IndexOf(format);
    if (id >= 0) return FormatV(type, id, args);
    char raw[1024] = {};
    if (format) _vsnprintf_s(raw, sizeof(raw), _TRUNCATE, format, args);
    return FromText(type, raw);
}

LocalizedNotice::LocalizedNotice(BYTE type, int id, ...)
{
    va_list args;
    va_start(args,id);
    *this = FormatV(type,id,args);
    va_end(args);
}

LocalizedNotice LocalizedNotice::FromText(BYTE type, const char *text)
{
    LocalizedNotice notice;
    auto current = std::atomic_load(&activeCatalog);
    const auto found = current->byId.find(lMsg.IndexOf(text));
    for (int i=NoticeLegacy; i<=NoticeChinese; ++i) {
        NoticeLanguage lane = (NoticeLanguage)i;
        bool localized = found != current->byId.end();
        const char *value = localized ? entryText(found->second,lane) : text;
        notice.SetText(lane, type, value ? value : "", localized && lane != NoticeLegacy);
    }
    return notice;
}

LocalizedNotice LocalizedNotice::FromTranslations(BYTE type, const char *english, const char *chineseUtf8)
{
    LocalizedNotice notice;
    notice.SetText(NoticeLegacy, type, english, false);
    notice.SetText(NoticeEnglish, type, english, true);
    notice.SetText(NoticeChinese, type, chineseUtf8, true);
    return notice;
}

LocalizedNotice& LocalizedNotice::SetStyle(BYTE count, WORD delay, DWORD color, BYTE speed)
{
    for (auto& packet : packets) {
        packet.count = count;
        packet.delay = delay;
        packet.color = color;
        packet.speed = speed;
    }
    return *this;
}

const char *LocalizedNotice::TextFor(int index) const
{
    return packets[sessionLanguage(index)].text;
}

bool LocalizedNotice::LocalTextFor(int index, char *out, size_t capacity) const
{
    if (!out || !capacity) return false;
    out[0] = 0;
    NoticeLanguage lane = sessionLanguage(index);
    const Packet& p = packets[lane];
    if ((p.style & 0x80) == 0) {
        size_t bytes = strlen(p.text) + 1;
        if (bytes > capacity) return false;
        memcpy(out, p.text, bytes);
        return true;
    }
    wchar_t wide[242];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p.text, -1, wide, _countof(wide)))
        return false;
    BOOL usedDefault = FALSE;
    UINT page = lane == NoticeChinese ? 936 : 1252;
    int bytes = WideCharToMultiByte(page, WC_NO_BEST_FIT_CHARS, wide, -1, NULL, 0, NULL, NULL);
    if (bytes < 1 || size_t(bytes) > capacity) return false;
    if (!WideCharToMultiByte(page, WC_NO_BEST_FIT_CHARS, wide, -1, out, bytes, NULL, &usedDefault)
        || usedDefault) {
        out[0] = 0;
        return false;
    }
    return true;
}

void LocalizedNotice::SendTo(int index) const
{
    if (index < OBJ_STARTUSERINDEX || index >= OBJMAX) return;
    // DataSend rewrites the header in place when the English protocol is enabled.
    Packet packet = packets[sessionLanguage(index)];
    DataSend(index, (LPBYTE)&packet, packet.length);
}

void LocalizedNotice::SendAll() const
{
    for (int i=OBJ_STARTUSERINDEX; i<OBJMAX; ++i)
        if (gObj[i].Type == OBJ_USER && gObj[i].Connected == PLAYER_PLAYING) SendTo(i);
}

void LocalizedNotice::SendMap(int map) const
{
    for (int i=OBJ_STARTUSERINDEX; i<OBJMAX; ++i)
        if (gObj[i].Type == OBJ_USER && gObj[i].Connected == PLAYER_PLAYING && gObj[i].MapNumber == map)
            SendTo(i);
}

void LocalizedNotice::SendGuild(const _GUILD_INFO_STRUCT *guild) const
{
    if (!guild) return;
    for (int j=0; j<MAX_USER_GUILD; ++j)
        if (guild->Use[j] > 0 && guild->Index[j] >= 0) SendTo(guild->Index[j]);
}

namespace {
const char relayTag[6] = {0, 'T', 'T', 'M', 'L', 1};

const char *relaySignature(int id)
{
    switch (id) {
    case MSGGET(6,199):
    case MSGGET(12,228): case MSGGET(12,229): case MSGGET(12,230):
    case MSGGET(12,231): case MSGGET(12,234): case MSGGET(12,235):
    case MSGGET(14,124): return "";
    case MSGGET(6,188):
    case MSGGET(12,236): case MSGGET(12,237): case MSGGET(12,238): case MSGGET(12,239):
    case MSGGET(14,125): return "d";
    case MSGGET(6,197): case MSGGET(6,198): case MSGGET(14,132): return "s";
    case MSGGET(13,63): case MSGGET(13,64): return "sd";
    default: return NULL;
    }
}
}

NoticeRelay::NoticeRelay(int key, int value, const char *text) : id((WORD)key), number(value)
{
    memcpy(tag, relayTag, sizeof(tag));
    memset(name, 0, sizeof(name));
    if (text) strncpy_s(name, sizeof(name), text, _TRUNCATE);
}

bool NoticeRelay::Read(const char *field, size_t capacity, NoticeRelay& out)
{
    static_assert(sizeof(NoticeRelay) == 32, "inter-server notice wire size");
    if (capacity < sizeof(out) || memcmp(field, relayTag, sizeof(relayTag)) != 0) return false;
    NoticeRelay message;
    memcpy(&message, field, sizeof(message));
    const char *expected = relaySignature(message.id);
    std::string actual;
    if (!expected || !memchr(message.name, 0, sizeof(message.name)) ||
        !signature(lMsg.Get(message.id), actual) || actual != expected) return false;
    out = message;
    return true;
}

LocalizedNotice NoticeRelay::Format(BYTE type) const
{
    const char *args = relaySignature(id);
    if (!args) return LocalizedNotice::FromText(type, "");
    if (*args == 'd') return LocalizedNotice(type,id,number);
    if (*args == 's') {
        if (args[1] == 'd') return LocalizedNotice(type,id,name,number);
        return LocalizedNotice(type,id,name);
    }
    return LocalizedNotice(type,id);
}
