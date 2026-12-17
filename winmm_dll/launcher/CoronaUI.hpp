#pragma once
#include "Corona.hpp"
#include <commdlg.h>
#include <commctrl.h>
#include "resource.h"

namespace Corona {
struct ModeControls {
    Selection state;
    void networkControls(HWND window) {
        state.network=IsDlgButtonChecked(window,IDC_ENABLE_PROXY)==BST_CHECKED?1:0;
        for(int id:{IDC_PROXY_PATH,IDC_PROXY_BROWSE})EnableWindow(GetDlgItem(window,id),state.network);
        for(int id:{IDC_FPU_MODE,IDC_DESYNC_LOG,IDC_DESYNC_CONTINUE})
            EnableWindow(GetDlgItem(window,id),!active&&state.network);
    }
    bool active=false;
    void refresh(HWND window) {
        bool selected=SendDlgItemMessageW(window,IDC_GAME_MODE,CB_GETCURSEL,0,0)==1;
        active=selected;
        state.corona=selected;
        networkControls(window);
        EnableWindow(GetDlgItem(window,gameBrowser),!active);
        const W text=state.file.empty()?L"请选择 corona_3.259.lyi":state.file;
        SetDlgItemTextW(window,IDC_CORONA_FILE,text.c_str());
        SendDlgItemMessageW(window,IDC_CORONA_FILE,EM_SETSEL,text.size(),text.size());
        SendDlgItemMessageW(window,IDC_CORONA_FILE,EM_SCROLLCARET,0,0);
        EnableWindow(GetDlgItem(window,IDC_CORONA_FILE),active);
        InvalidateRect(GetDlgItem(window,playGame),nullptr,TRUE);
    }
    void init(HWND window,const W& game) {
        state=read(game);
        if(state.network>=0)CheckDlgButton(window,IDC_ENABLE_PROXY,state.network?BST_CHECKED:BST_UNCHECKED);
        auto combo=Windows::createControl(window,IDC_GAME_MODE,WC_COMBOBOXW,{},
            WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,0,67,414,178,112).release();
        for(auto s:{L"原版  1.12",L"日冕  3.259"})
            SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s));
        SendMessageW(combo,CB_SETCURSEL,state.corona?1:0,0);
        Windows::createControl(window,IDC_CORONA_FILE,WC_EDITW,L"",
            WS_VISIBLE|WS_BORDER|ES_READONLY|ES_AUTOHSCROLL,0,252,414,361,23).release();
        Windows::createControl(window,IDC_CORONA_BROWSE,WC_BUTTONW,L"选择日冕资源…",
            WS_VISIBLE|WS_TABSTOP,0,620,413,113,26).release();
        for(int id:{IDC_GAME_MODE,IDC_CORONA_FILE,IDC_CORONA_BROWSE})
            SendDlgItemMessageW(window,id,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
        refresh(window);
    }
    void browse(HWND window,const W& game) {
        wchar_t buf[MAX_PATH]{};
        auto initial=parent(state.file);
        OPENFILENAMEW dlg{};
        dlg.lStructSize=sizeof(dlg);
        dlg.hwndOwner=window;dlg.lpstrFile=buf;dlg.nMaxFile=MAX_PATH;
        dlg.lpstrTitle=L"选择日冕主资源 · CoronaData\\Corona\\corona_3.259.lyi";
        dlg.lpstrFilter=L"日冕 3.259 主资源 (corona_3.259.lyi)\0corona_3.259.lyi\0日冕资源 (*.lyi)\0*.lyi\0\0";
        if(!initial.empty()&&GetFileAttributesW(initial.c_str())!=INVALID_FILE_ATTRIBUTES)
            dlg.lpstrInitialDir=initial.c_str();
        dlg.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_HIDEREADONLY|OFN_EXPLORER;
        if(!GetOpenFileNameW(&dlg)) {
            if(CommDlgExtendedError())MessageBoxW(window,L"资源选择窗口未能打开。",L"日冕",MB_ICONERROR);
            return;
        }
        auto error=resourceError(buf);
        if(!error.empty()) {MessageBoxW(window,error.c_str(),L"日冕资源",MB_ICONWARNING);return;}
        state.file=buf;
        SendDlgItemMessageW(window,IDC_GAME_MODE,CB_SETCURSEL,1,0);
        refresh(window);
        if(!save(game,state))MessageBoxW(window,L"已选择资源，但无法保存路径。请检查 RA3-Corona 文件夹。",L"日冕",MB_ICONWARNING);
    }
};
}
