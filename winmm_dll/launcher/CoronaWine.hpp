#pragma once
#include <tlhelp32.h>
#include <cstring>
namespace Corona {

// Only affect RA3 1.12 in the current Wine bottle. Never replace files in Data.
class WineSettings {
    HKEY key=nullptr;
    struct Value {
        const wchar_t *name,*wanted;
        DWORD type=0;
        bool existed=false,changed=false;
        std::vector<BYTE> saved;
        Value(const wchar_t* n,const wchar_t* w):name(n),wanted(w){}
        DWORD size() const {return DWORD((wcslen(wanted)+1)*sizeof(wchar_t));}
    };
    Value items[4]={{L"msvcr80",L"native"},{L"*msvcr80",L"native"},
                    {L"winmm",L"builtin"},{L"*winmm",L"builtin"}};
    bool set(Value& v) {
        DWORD n=0;
        auto r=RegQueryValueExW(key,v.name,nullptr,&v.type,nullptr,&n);
        if(r==ERROR_SUCCESS) {
            if(n>4096) return false;
            v.existed=true;v.saved.resize(n);
            if(RegQueryValueExW(key,v.name,nullptr,&v.type,v.saved.data(),&n)!=ERROR_SUCCESS||
               n!=v.saved.size()) return false;
        } else if(r!=ERROR_FILE_NOT_FOUND) return false;
        return v.changed=RegSetValueExW(key,v.name,0,REG_SZ,
                     reinterpret_cast<const BYTE*>(v.wanted),v.size())==ERROR_SUCCESS;
    }
public:
    WineSettings()=default;
    WineSettings(const WineSettings&)=delete;
    ~WineSettings() {restore();if(key) RegCloseKey(key);}
    bool enable(bool soundOnly=false,bool proxy=false) {
        if(!GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"wine_get_version"))return false;
        if(RegCreateKeyExW(HKEY_CURRENT_USER,LR"(Software\Wine\AppDefaults\ra3_1.12.game\DllOverrides)",
                0,nullptr,REG_OPTION_VOLATILE,KEY_QUERY_VALUE|KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)
            return false;
        if(soundOnly && proxy)items[2].wanted=items[3].wanted=L"native,builtin";
        for(int i=soundOnly?2:0;i<4;i++)if(!set(items[i])) {restore();return false;}
        if(!soundOnly)logline(L"RA3 only: native MSVCR80, builtin WINMM");
        return true;
    }
    void restore() {
        bool changed=false,ok=true;
        for(auto& v:items) if(v.changed) {
            DWORD type=0,n=v.size();BYTE cur[32]{};
            auto r=RegQueryValueExW(key,v.name,nullptr,&type,cur,&n);
            if(r==ERROR_SUCCESS&&type==REG_SZ&&n==v.size()&&!std::memcmp(cur,v.wanted,n)) {
                r=v.existed ? RegSetValueExW(key,v.name,0,v.type,v.saved.data(),DWORD(v.saved.size()))
                            : RegDeleteValueW(key,v.name);
                if(r!=ERROR_SUCCESS) {ok=false;continue;}
                changed=true;
            } else if(r!=ERROR_SUCCESS&&r!=ERROR_FILE_NOT_FOUND&&r!=ERROR_MORE_DATA) {ok=false;continue;}
            v.changed=false;
        }
        if(!ok) logline(L"WARNING: Could not restore Wine settings");
        else if(changed)logline(L"Wine app settings restored");
    }
};

static DWORD runningGame(DWORD parent=0) {
    HANDLE h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(h==INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W p{};p.dwSize=sizeof(p);
    DWORD pid=0;
    for(BOOL ok=Process32FirstW(h,&p);ok;ok=Process32NextW(h,&p))
        if((!parent||p.th32ParentProcessID==parent)&&!_wcsicmp(p.szExeFile,L"RA3_1.12.game")){
            pid=p.th32ProcessID;break;
        }
    CloseHandle(h);return pid;
}
static bool gameStarted(DWORD pid) {
    HANDLE h=CreateToolhelp32Snapshot(TH32CS_SNAPMODULE,pid);
    if(h==INVALID_HANDLE_VALUE)return false;
    MODULEENTRY32W m{};m.dwSize=sizeof(m);
    W winmm,crt;DWORD size=0,mmSize=0;
    for(BOOL ok=Module32FirstW(h,&m);ok;ok=Module32NextW(h,&m)){
        if(!_wcsicmp(m.szModule,L"winmm.dll")){winmm=m.szExePath;mmSize=m.modBaseSize;}
        if(!_wcsicmp(m.szModule,L"msvcr80.dll")){crt=m.szExePath;size=m.modBaseSize;}
    }
    CloseHandle(h);
    if(winmm.empty()||crt.empty())return false;
    logline(L"RA3 PID "+std::to_wstring(pid)+L" WINMM "+winmm+L" SizeOfImage "+std::to_wstring(mmSize));
    logline(L"MSVCR80 "+crt+L" SizeOfImage "+std::to_wstring(size));
    // Wine may keep the local file name even for a builtin module. Compare image sizes instead.
    if(size==0x9b000 && mmSize==0xbe000)logline(L"Sizes match Microsoft VC80 x86 6229 and CrossOver 26.3 builtin WINMM.");
    else if(mmSize==0x23000)logline(L"WARNING: WINMM image size matches the original RA3 proxy.");
    else logline(L"Module sizes differ from this build's test setup. Confirm with a CrossOver load log.");
    return true;
}

} // namespace Corona
