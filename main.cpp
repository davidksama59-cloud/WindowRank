#define _WIN32_WINNT 0x0601
#define WINVER 0x0601
#define NOMINMAX
// libc++ supports a compact termination handler for non-console builds.
#if defined(__clang__) && !defined(LAYERS_TEST)
#define _LIBCPP_VERBOSE_ABORT(...) __builtin_abort()
#endif

#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <vector>
#include <map>
#include <algorithm>
#include <string>
#include <cstdio>
#include <cwchar>
#include "storage.h"
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#include "engine.h"
#include "panel.h"
#include "events.h"

#ifdef LAYERS_TEST
#include "checks.h"
#endif

int WINAPI wWinMain(HINSTANCE app,HINSTANCE,LPWSTR args,int){
    instance=app;
    typedef BOOL(WINAPI *DpiFn)(HANDLE);
    auto aware=(DpiFn)GetProcAddress(GetModuleHandleW(L"user32"),"SetProcessDpiAwarenessContext");
    if(!aware||!aware((HANDLE)-4)){
        auto legacy=(BOOL(WINAPI*)())GetProcAddress(GetModuleHandleW(L"user32"),"SetProcessDPIAware");
        if(legacy)legacy();
    }
#ifdef LAYERS_TEST
    testing=!wcscmp(args,L"--frame-check")||!wcscmp(args,L"--menu-host")||!wcscmp(args,L"--menu-test")||!wcscmp(args,L"--test")||!wcscmp(args,L"--preview")||!wcscmp(args,L"--idle");
#endif
    const wchar_t* name=testing?L"WindowLayersTestHost":L"WindowLayersNativeHost";
    HANDLE guard=nullptr;
    if(!testing){
        guard=CreateMutexW(nullptr,FALSE,L"Local\\WindowLayersApp");
        if(!guard||GetLastError()==ERROR_ALREADY_EXISTS){
            HWND existing=FindWindowW(name,nullptr);
            if(existing)PostMessageW(existing,OPEN,0,0);
            else MessageBoxW(nullptr,L"旧版仍在运行。请先从托盘菜单选择“停止并退出”。",L"WindowRank",MB_OK);
            return 0;
        }
    }
    wchar_t path[4096]={};
    GetModuleFileNameW(nullptr,path,4096);exe=path;
    WNDCLASSW wc={};
    wc.lpfnWndProc=ownerProc;wc.hInstance=instance;wc.lpszClassName=name;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));wc.hIcon=wc.hIcon?wc.hIcon:LoadIconW(nullptr,IDI_APPLICATION);
    if(!RegisterClassW(&wc))return 2;
    wc.lpfnWndProc=panelProc;wc.lpszClassName=L"LayersNativePanel";
    if(!RegisterClassW(&wc))return 3;
    owner=CreateWindowExW(WS_EX_TOOLWINDOW,name,L"WindowRank",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_MAXIMIZEBOX|WS_THICKFRAME,0,0,1,1,nullptr,nullptr,instance,nullptr);
    if(!owner)return 4;
#ifdef LAYERS_TEST
    if(testing)return checks(args);
#endif
    if(!GetEnvironmentVariableW(L"LOCALAPPDATA",path,4096))return 5;
    wstring folder=wstring(path)+L"\\WindowLayers";
    CreateDirectoryW(folder.c_str(),nullptr);config=folder+L"\\levels.txt";load();
    shellRestart=RegisterWindowMessageW(L"TaskbarCreated");
    tray.cbSize=sizeof(tray);tray.hWnd=owner;tray.uID=1;tray.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
    tray.hIcon=wc.hIcon;tray.uCallbackMessage=TRAY;lstrcpyW(tray.szTip,L"WindowRank");
    bool added=Shell_NotifyIconW(NIM_ADD,&tray)!=FALSE;
    watch();scan();
    if(!added||wcscmp(args,L"--tray"))openPanel();
    MSG msg;
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    shutdown();CloseHandle(guard);return 0;
}
