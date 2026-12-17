#pragma once
#include "WindowsWrapper.hpp"
#include <cstdio>
#include <string>
#include <vector>

namespace Corona {
using W=std::wstring;
inline W parent(const W& p) {
    auto i=p.find_last_of(L"\\/");
    return i==W::npos ? W{} : p.substr(0,i);
}
inline bool exists(const W& p) {
    WIN32_FILE_ATTRIBUTE_DATA info{};
    return GetFileAttributesExW(p.c_str(),GetFileExInfoStandard,&info) &&
        !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) && (info.nFileSizeHigh||info.nFileSizeLow);
}
inline W folderFor(const W& game) {
    // Both a sibling installation and an RA3-Corona subdirectory are supported.
    W local=game+L"RA3-Corona";
    if(exists(local+L"\\bin\\ra3_bn_route1b_launcher.exe"))return local;
    wchar_t buf[1024]{};
    auto len=GetFullPathNameW((game+L"..\\RA3-Corona").c_str(),1024,buf,nullptr);
    return len&&len<1024 ? W(buf) : local;
}
inline W nativePath(const W& game) {
    auto path=game+L"ra3bn.ini";
    if(FILE* f=_wfopen(path.c_str(),L"rb")) {
        char line[4096]{};
        while(fgets(line,sizeof(line),f)) {
            std::string s(line);
            if(s.rfind("path=",0)==0 && s.size()>5) {
                fclose(f);
                return Windows::toWide(s.substr(5,s.find_first_of("\r\n")-5));
            }
        }
        fclose(f);
    }
    return LR"(C:\users\crossover\AppData\Local\Programs\RA3BattleNet\RA3BattleNetData\Contents\NativeDll.dll)";
}
struct Selection {bool corona=false;W file;int network=-1;};
inline Selection read(const W& game) {
    Selection r;
    if(FILE* f=_wfopen((folderFor(game)+L"\\selection.txt").c_str(),L"rb")) {
        char line[4096]{};
        if(fgets(line,sizeof(line),f))r.corona=std::string(line).rfind("corona3259",0)==0;
        if(fgets(line,sizeof(line),f)){
            std::string path(line);
            r.file=Windows::toWide(path.substr(0,path.find_first_of("\r\n")));
        }
        if(fgets(line,sizeof(line),f))r.network=line[0]=='1'?1:0;
        fclose(f);
    }
    return r;
}
inline bool save(const W& game,const Selection& p) {
    W path=folderFor(game)+L"\\selection.txt";
    auto data=Windows::toBytes((p.corona?L"corona3259\r\n":L"vanilla\r\n")+p.file+L"\r\n"+(p.network<0?L"":(p.network?L"1\r\n":L"0\r\n")));
    W tmp=path+L".tmp."+std::to_wstring(GetCurrentProcessId());
    if(FILE* f=_wfopen(tmp.c_str(),L"wb")) {
        bool ok=fwrite(data.data(),1,data.size(),f)==data.size();
        if(fclose(f)==0&&ok&&MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING))return true;
        DeleteFileW(tmp.c_str());
    }
    return false;
}
inline W online(const W& file) {
    auto data=parent(parent(file));
    W f=data+L"\\OnlineData.json";
    if(exists(f))return f;
    return parent(data)+L"\\Data\\OnlineData.json";
}
inline W resourceError(const W& file) {
    if(file.empty())return L"请选择日冕主资源文件 corona_3.259.lyi。";
    if(file.find_first_of(L"\"\r\n;")!=W::npos || file.size()>=MAX_PATH || file.size()<4 ||
       file[1]!=L':' || file[2]!=L'\\')return L"请选择本机盘符下的资源文件，路径应少于 260 个字符且不包含分号。";
    if(_wcsicmp(file.substr(file.find_last_of(L'\\')+1).c_str(),L"corona_3.259.lyi"))
        return L"此版支持日冕 3.259，请选择 corona_3.259.lyi，不能选择 BGM 音乐包。";
    if(!exists(file))return L"找不到日冕主资源，请检查磁盘是否已挂载，或重新选择。\n"+file;
    if(!exists(online(file)))
        return L"缺少配套的 OnlineData.json。请在完整的日冕安装中选择 CoronaData\\Corona\\corona_3.259.lyi。\n"+parent(parent(file));
    return {};
}
struct Modules {
    W bridge,lyi,enhancer;
};
inline Modules modules(const W& file,const W& native,bool network) {
    W root=parent(parent(parent(file)));
    W third=parent(parent(parent(native)))+L"\\ThirdParty";
    W tools=network?third:root+L"\\tools";
    W bin=network?third:root+L"\\bin";
    return {tools+L"\\RA3LuaBridge.dll",bin+L"\\Lyi.dll",tools+L"\\EnhancerCorona.dll"};
}
inline W check(const W& game,const W& file,const W& native,bool network) {
    W msg=resourceError(file);
    if(!msg.empty())return msg;
    if(network&&(native.empty()||native.find_first_of(L"\"\r\n")!=W::npos||!exists(native)||
       _wcsicmp(native.substr(native.find_last_of(L"\\/")+1).c_str(),L"NativeDll.dll")))
        return L"日冕联机需要战网 2.0。请在战网路径中选择 RA3BattleNetData\\Contents\\NativeDll.dll。";
    auto mod=modules(file,native,network);
    W bin=folderFor(game)+L"\\bin\\";
    for(const W& f:{bin+L"ra3_bn_route1b_launcher.exe",bin+L"ra3_bn_wine_helper.dll",
          mod.bridge,mod.enhancer,mod.lyi,game+L"Data\\RA3_1.12.game"})
        if(!exists(f))return L"缺少日冕组件，请检查文件路径。\n"+f;
    return {};
}
}
