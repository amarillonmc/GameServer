#pragma once
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <cerrno>
#include <climits>

// Registrations belong to this GS instance. Keep the original paths and shop IDs intact.
namespace StudioBindings {
const int ShopLimit = 64;
const int BagBegin = 84;
const int BagLimit = 256;
inline SRWLOCK& StockLock() {
    static SRWLOCK lock = SRWLOCK_INIT;
    return lock;
}
// The reload menu and the network workers share stock, packing data and the NPC index.
struct ReadStock {
    ReadStock() { AcquireSRWLockShared(&StockLock()); }
    ~ReadStock() { ReleaseSRWLockShared(&StockLock()); }
    ReadStock(const ReadStock&) = delete;
};
struct WriteStock {
    WriteStock() { AcquireSRWLockExclusive(&StockLock()); }
    ~WriteStock() { ReleaseSRWLockExclusive(&StockLock()); }
    WriteStock(const WriteStock&) = delete;
};
inline int Number(const wchar_t* section,const wchar_t* key,int fallback) {
    return GetPrivateProfileIntW(section,key,fallback,L".\\StudioBindings.ini");
}
inline bool ValidName(const std::wstring& name) {
    if(name.size()<4 || name.size()>255 || _wcsicmp(name.c_str()+name.size()-4,L".txt")) return false;
    if(name.find_first_of(L"<>:\"/\\|?*")!=std::wstring::npos) return false;
    for(size_t i=0;i<name.size();++i) if(name[i]<32 || (name[i]>=127 && name[i]<=159)) return false;
    std::wstring device=name.substr(0,name.find(L'.'));
    while(!device.empty() && device.back()==L' ') device.pop_back();
    const wchar_t* reserved[]={L"CON",L"NUL",L"PRN",L"AUX",L"CONIN$",L"CONOUT$"};
    for(size_t i=0;i<_countof(reserved);++i) if(!_wcsicmp(device.c_str(),reserved[i])) return false;
    if(device.size()==4 && (!_wcsnicmp(device.c_str(),L"COM",3) || !_wcsnicmp(device.c_str(),L"LPT",3)) &&
       wcschr(L"123456789\u00b9\u00b2\u00b3",device[3])) return false;
    return true;
}
inline bool File(const wchar_t* section,const wchar_t* directory,std::wstring& path, bool* configured = NULL) {
    wchar_t name[258]={};
    DWORD count=GetPrivateProfileStringW(section,L"File",L"",name,_countof(name),L".\\StudioBindings.ini");
    if (configured) *configured = count != 0;
    if(!count || count>=_countof(name)-1 || !ValidName(name))return false;
    std::wstring relative=std::wstring(L"..\\Data\\")+directory+L"\\"+name;
    DWORD needed=GetFullPathNameW(relative.c_str(),0,NULL,NULL);
    if(!needed)return false;
    std::vector<wchar_t> full(needed);
    DWORD length=GetFullPathNameW(relative.c_str(),needed,&full[0],NULL);
    if(!length || length>=needed)return false;
    path.assign(&full[0],length);
    if(path.size()>=MAX_PATH)
        path=path.compare(0,2,L"\\\\")==0 ? L"\\\\?\\UNC\\"+path.substr(2) : L"\\\\?\\"+path;
    return true;
}
inline bool Tokens(const std::string& line, std::vector<std::string>& out) {
    out.clear();
    size_t pos=0;
    while(pos<line.size()) {
        while(pos<line.size() && isspace((unsigned char)line[pos])) ++pos;
        if(pos==line.size() || line[pos]==';' || line.compare(pos,2,"//")==0) break;
        if(line[pos]=='"') {
            size_t end=line.find('"',pos+1);
            if(end==std::string::npos) return false;
            out.push_back(line.substr(pos+1,end-pos-1)); pos=end+1;
        } else {
            size_t start=pos++;
            while(pos<line.size() && !isspace((unsigned char)line[pos]) && line[pos]!=';' && line.compare(pos,2,"//")!=0) ++pos;
            out.push_back(line.substr(start,pos-start));
        }
    }
    return true;
}
inline bool Integer(const std::string& value,int lo,int hi,int& result) {
    errno=0; char* end=NULL; long n=strtol(value.c_str(),&end,10);
    if(value.empty() || *end || errno || n<lo || n>hi) return false;
    result=(int)n;return true;
}
inline bool Fields(const std::vector<std::string>& tokens,size_t start,const int* maxima,int count,int* values) {
    if(tokens.size()!=start+count) return false;
    for(int i=0;i<count;++i) if(!Integer(tokens[start+i],0,maxima[i],values[i])) return false;
    return true;
}
}
