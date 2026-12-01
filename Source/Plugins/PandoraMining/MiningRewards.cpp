#include "stdafx.h"
#include "MiningRewards.h"
#include "DBSockMng.h"
#include "logproc.h"
#include <objbase.h>

namespace MiningRewards {
namespace {
using namespace MiningWire;
const char directory[]=".\\PandoraMiningOutbox";
struct JournalLock {
    CRITICAL_SECTION mutex;
    JournalLock() { InitializeCriticalSection(&mutex); }
    ~JournalLock() { DeleteCriticalSection(&mutex); }
} journal;
struct Guard {
    Guard() { EnterCriticalSection(&journal.mutex); }
    ~Guard() { LeaveCriticalSection(&journal.mutex); }
};
void Path(const BatchId& id,char (&path)[MAX_PATH]) {
    static const char digits[]="0123456789abcdef";
    char hex[33]={};
    for (unsigned int i=0;i<sizeof(id.bytes);++i) {
        hex[i*2]=digits[id.bytes[i]>>4]; hex[i*2+1]=digits[id.bytes[i]&15];
    }
    sprintf_s(path,"%s\\%s.mine",directory,hex);
}
DWORD Checksum(const Batch& b,DWORD size) {
    DWORD value=0xFFFFFFFF;
    const BYTE* bytes=reinterpret_cast<const BYTE*>(&b);
    for (DWORD i=0;i<size;++i) {
        value^=bytes[i];
        for (int bit=0;bit<8;++bit) value=(value>>1)^((0-(value&1))&0xEDB88320);
    }
    return ~value;
}
enum ReadResult { Unavailable, Damaged, Complete };
ReadResult Read(const char* path,Batch& b) {
    HANDLE f=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f==INVALID_HANDLE_VALUE) return Unavailable;
    LARGE_INTEGER size={};
    DWORD crc=0,read=0;
    ReadResult result=Unavailable;
    if (GetFileSizeEx(f,&size)) {
        result=Damaged;
        if (size.QuadPart>=sizeof(crc)+Size(1) && size.QuadPart<=sizeof(crc)+sizeof(Batch)) {
            DWORD length=size.LowPart-sizeof(crc);
            if (!ReadFile(f,&crc,sizeof(crc),&read,NULL) || read!=sizeof(crc) ||
                !ReadFile(f,&b,length,&read,NULL) || read!=length) result=Unavailable;
            else if (Valid(b,length) && b.status==Request && Checksum(b,length)==crc) result=Complete;
        }
    }
    CloseHandle(f);
    return result;
}
bool Same(const char* path,const Batch& candidate) {
    Batch existing;
    return Read(path,existing)==Complete && existing.lineCount==candidate.lineCount &&
        !memcmp(&existing,&candidate,Size(candidate.lineCount));
}
// MoveFileEx without REPLACE publishes exactly one complete, flushed file.
bool Publish(const char* temp,const char* path,const Batch& b) {
    if (MoveFileExA(temp,path,MOVEFILE_WRITE_THROUGH)) return true;
    if (!Same(path,b)) return false;
    DeleteFileA(temp);
    return true;
}
bool Journal(const Batch& b) {
    if (!CreateDirectoryA(directory,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS) return false;
    char path[MAX_PATH],temp[MAX_PATH];
    Path(b.id,path);
    if (GetFileAttributesA(path)!=INVALID_FILE_ATTRIBUTES) return Same(path,b);
    sprintf_s(temp,"%s.%lu.%lu.pending",path,GetCurrentProcessId(),GetCurrentThreadId());
    // A previous shutdown can leave a complete file before the atomic rename.
    if (Same(temp,b)) return Publish(temp,path,b);
    HANDLE f=CreateFileA(temp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f==INVALID_HANDLE_VALUE) return false;
    const DWORD size=Size(b.lineCount),crc=Checksum(b,size);
    DWORD wrote=0;
    bool ok=WriteFile(f,&crc,sizeof(crc),&wrote,NULL) && wrote==sizeof(crc) &&
        WriteFile(f,&b,size,&wrote,NULL) && wrote==size && FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok) { DeleteFileA(temp); return false; }
    return Publish(temp,path,b);
}
void Send(Batch& b) { cDBSMng.Send(reinterpret_cast<char*>(&b),Size(b.lineCount)); }
}
bool NewId(BatchId& id) {
    GUID value={};
    if (FAILED(CoCreateGuid(&value))) return false;
    memcpy(id.bytes,&value,sizeof(value)); return true;
}
bool Enqueue(const BatchId& id,const char* account,const char* name,const Line* lines,unsigned int lineCount) {
    if (!lines || !lineCount || lineCount>MiningWire::MaxLines || !account || !name ||
        strnlen_s(account,11)>10 || strnlen_s(name,11)>10) return false;
    MiningWire::Batch b={};
    unsigned int length=MiningWire::Size(lineCount);
    b.marker=0xC2; b.high=(BYTE)(length>>8); b.low=(BYTE)length; b.head=MiningWire::Head; b.version=MiningWire::Version;
    b.id=id; strcpy_s(b.account,account); strcpy_s(b.name,name); b.lineCount=(WORD)lineCount;
    memcpy(b.lines,lines,sizeof(Line)*lineCount);
    if (!MiningWire::Valid(b,length)) return false;
    {
        Guard guard;
        if (!Journal(b)) {
            LogAddTD("[Mining] Unable to persist settlement for [%s][%s]",account,name);
            return false;
        }
    }
    Send(b);
    return true;
}
void Tick() {
    // Resume the enumeration on the next tick to bound work during Link outages.
    static HANDLE search=INVALID_HANDLE_VALUE;
    static DWORD last;
    WIN32_FIND_DATAA file={};
    Guard guard;
    DWORD now=GetTickCount();
    if (last && now-last<(search==INVALID_HANDLE_VALUE?5000u:1000u)) return;
    last=now;
    for (int i=0;i<32;++i) {
        if (search==INVALID_HANDLE_VALUE) {
            search=FindFirstFileA(".\\PandoraMiningOutbox\\*.mine*", &file);
            if (search==INVALID_HANDLE_VALUE) return;
        } else if (!FindNextFileA(search,&file)) {
            FindClose(search); search=INVALID_HANDLE_VALUE; return;
        }
        const char* ext=strrchr(file.cFileName,'.');
        if (!ext || (strcmp(ext,".mine") && strcmp(ext,".pending"))) continue;
        char path[MAX_PATH],target[MAX_PATH];
        if (strlen(directory)+strlen(file.cFileName)+sizeof("\\")>sizeof(path)-sizeof(".corrupt")) continue;
        sprintf_s(path,"%s\\%s",directory,file.cFileName);
        MiningWire::Batch b;
        ReadResult result=Read(path,b);
        if (result==Damaged) {
            char review[MAX_PATH]; sprintf_s(review,"%s.corrupt",path);
            if (MoveFileExA(path,review,MOVEFILE_WRITE_THROUGH))
                LogAddTD("[Mining] Invalid journal checksum or layout, preserved %s",review);
        }
        if (result!=Complete) continue;
        Path(b.id,target);
        if (!strcmp(ext,".pending")) {
            size_t prefix=strlen(target);
            if (_strnicmp(path,target,prefix) || path[prefix]!='.' || !Publish(path,target,b)) continue;
        } else if (_stricmp(path,target)) continue;
        Send(b);
    }
}
void Receive(const unsigned char* packet,int length) {
    if (!packet || length<(int)MiningWire::Size(1) || length>(int)sizeof(MiningWire::Batch)) return;
    MiningWire::Batch echoed;
    memcpy(&echoed,packet,length);
    if (!MiningWire::Valid(echoed,length) || echoed.status==MiningWire::Request || echoed.status==MiningWire::Retry) return;
    const int result=echoed.status; echoed.status=MiningWire::Request;
    char path[MAX_PATH]; Path(echoed.id,path);
    Guard guard;
    if (!Same(path,echoed)) return;
    if (result==MiningWire::Committed) {
        DeleteFileA(path);
    } else {
        char review[MAX_PATH]; sprintf_s(review,"%s.%s",path,result==MiningWire::Conflict?"conflict":"missing");
        if (MoveFileExA(path,review,MOVEFILE_WRITE_THROUGH))
            LogAddTD("[Mining] Settlement requires review [%s][%s], preserved %s",echoed.account,echoed.name,review);
    }
}
}
