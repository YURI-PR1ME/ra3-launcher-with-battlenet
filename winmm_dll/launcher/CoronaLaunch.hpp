#pragma once
#include "Corona.hpp"

namespace Corona {
static W logfile;
static void logline(const W& s) {
    if(FILE* f=_wfopen(logfile.c_str(),L"ab")) {
        auto str=Windows::toBytes(s+L"\r\n");
        fwrite(str.data(),1,str.size(),f);
        fclose(f);
    }
}

[[noreturn]] static void fail(const W& message) { throw std::runtime_error(Windows::toBytes(message)); }
static void folder(const W& d) {
    if(!CreateDirectoryW(d.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)
        fail(L"无法创建目录\n"+d);
}
static void writecfg(const W& path,const W& value) {
    FILE* file=_wfopen(path.c_str(),L"wb");
    if(!file) fail(L"无法写入日冕配置\n"+path);
    auto s=Windows::toBytes(value);
    auto n=fwrite(s.data(),1,s.size(),file);
    if(fclose(file)!=0||n!=s.size()) fail(L"写入日冕配置失败\n"+path);
}
static W quote(const W& s) {return L"\""+s+L"\"";}

}
#include "CoronaWine.hpp"

namespace Corona {
static DWORD launch(const W& game,const W& contents,const W& native,bool network,const W& base,
                    int width,int height,bool fullscreen) {
    W err=check(game,contents,native,network);
    if(!err.empty())fail(err);
    if(width<800||height<600||width>7680||height>7680)fail(L"日冕分辨率无效，请使用 800 × 600 或更高的分辨率。");
    Windows::Handle lock(CreateMutexW(nullptr,FALSE,L"Local\\Cartan_RA3_Corona3259"));
    if(!lock||GetLastError()==ERROR_ALREADY_EXISTS||runningGame())fail(L"请先退出已经运行的红警 3。");
    const W home=folderFor(game),logs=home+(network?L"\\logs":L"\\logs-offline"),run=home+L"\\runtime";
    folder(logs);folder(run);folder(run+L"\\logs");
    logfile=logs+L"\\start.log";
    DeleteFileW(logfile.c_str());
    logline(network?L"RA3.exe / Corona 3.259 + BattleNet 2.0":L"RA3.exe / Corona 3.259 offline");
    const auto mod=modules(contents,native,network);
    const W launcher=home+L"\\bin\\ra3_bn_route1b_launcher.exe";
    const W helper=home+L"\\bin\\ra3_bn_wine_helper.dll";
    const W exe=game+L"Data\\RA3_1.12.game",mods=parent(contents),data=online(contents);
    const W bridge=mod.bridge,lyi=mod.lyi;
    const W skudef=run+L"\\corona_3.259.skudef";
    W config=L"mod-game 1.12\r\n";
    if(exists(mods+L"\\coronaBGM_3.228.lyi"))config+=L"add-big "+mods+L"\\coronaBGM_3.228.lyi\r\n";
    config+=L"add-big "+contents+L"\r\n";
    writecfg(skudef,config);
    // Both Corona modes use builtin winmm. Only the online mode requests BattleNet.
    WineSettings settings;
    W cmd=quote(launcher)+L" --mode corona3259 --interactive";
    auto arg=[&](const W& name,const W& val){cmd+=L" --"+name+L" "+quote(val);};
    arg(L"game",exe);arg(L"base-skudef",base);arg(L"skudef",base);arg(L"mod-skudef",skudef);
    arg(L"launch-dir",run);// Single player uses the mod's own plugin, without the BattleNet integration.
    arg(L"helper-dll",network?helper:bridge);
    arg(L"lyi",lyi);arg(L"bridge",bridge);arg(L"online-data",data);
    auto extra=parent(mods)+LR"(\mods\corona)";
    if(GetFileAttributesW(extra.c_str())!=INVALID_FILE_ATTRIBUTES)arg(L"search-extra",extra);
    if(network) {
        arg(L"native-dll",native);arg(L"native-log-dir",logs);arg(L"double-relay",L"1");
    } else {
        SetEnvironmentVariableW(L"RA3_WINE_NATIVE_DLL",nullptr);
        cmd+=L" --disable-setting-pipe";
    }
    arg(L"helper-log",logs+L"\\helper.log");
    arg(L"launcher-log",logs+L"\\launcher.log");arg(L"telemetry-dir",logs);
    arg(L"xres",std::to_wstring(width));arg(L"yres",std::to_wstring(height));
    arg(L"enable-ui",L"1");
    if(fullscreen) cmd+=L" --fullscreen";
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    if(!settings.enable()) fail(L"无法使用 MAIN 的临时 Wine 配置");
    if(!CreateProcessW(launcher.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
          nullptr,run.c_str(),&si,&pi)) {
        auto e=GetLastError();
        settings.restore();
        fail(L"无法启动日冕组件，错误 "+std::to_wstring(e));
    }
    CloseHandle(pi.hThread);
    logline(L"Started Corona launcher. PID "+std::to_wstring(pi.dwProcessId));
    for(int i=0;i<120&&WaitForSingleObject(pi.hProcess,125)==WAIT_TIMEOUT;++i) {
        DWORD pid=runningGame(pi.dwProcessId);
        if(pid&&gameStarted(pid))break;
    }
    settings.restore();
    WaitForSingleObject(pi.hProcess,INFINITE);
    DWORD rc=1;GetExitCodeProcess(pi.hProcess,&rc);
    CloseHandle(pi.hProcess);
    logline(L"Launcher exit "+std::to_wstring(rc));

    if(rc!=0)fail(L"日冕退出，错误码 "+std::to_wstring(rc)+L"。请查看日志目录。\n"+logs);
    return rc;
}
} // namespace Corona
