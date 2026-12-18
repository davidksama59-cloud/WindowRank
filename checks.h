static void pump(){
    MSG msg;
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
}
static void waitForEvents(DWORD ms){
    DWORD start=GetTickCount();
    do{pump();Sleep(5);}while(GetTickCount()-start<ms);
}
static int otherProcessTest(){
    HWND h=FindWindowW(L"LayersOriginalMenuTest",L"Native menu test");
    if(!h)return 60;
    Window w={};w.h=h;w.tid=GetWindowThreadProcessId(h,&w.pid);w.app=L"Pair";assignSlot(w);
    wchar_t path[4096];DWORD len=4096;
    HANDLE proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,w.pid);
    if(!proc)return 61;
    bool valid=QueryFullProcessImageNameW(proc,0,path,&len) && !_wcsicmp(path,exe.c_str());CloseHandle(proc);
    if(!valid)return 62;
    changed(nullptr,EVENT_OBJECT_SHOW,h,0,0,0,0);
    changed(nullptr,EVENT_SYSTEM_FOREGROUND,h,0,0,0,0);
    if(!pending||dirtyCount!=1)return 110;
    flushEvents(false);
    if(!windows.count(h)||pending||dirtyCount)return 111;
    windows[h]=w;

    HMENU root=GetSystemMenu(h,FALSE);int before=GetMenuItemCount(root);
    if(GetMenuItemID(root,before-1)!=0xe000 || !startMenus())return 63;
    syncMenus();
    if(GetMenuItemCount(root)!=before+1)return 64;
    HMENU sub=GetSubMenu(root,before);
    for(int trial=0;trial<3;++trial){
        PostMessageW(h,WM_APP+99,trial,0);waitForEvents(220);
        if(!menuOwners.count(w.tid))return 80+trial;
        auto key=[h](int k){
            PostMessageW(h,WM_KEYDOWN,k,1);PostMessageW(h,WM_KEYUP,k,0xc0000001);
            waitForEvents(85);
        };
        key(VK_UP);
        if(trial==2)key(VK_UP);
        else{
            key(VK_RIGHT);
            RECT r;
            if(!GetMenuItemRect(nullptr,sub,0,&r))return 66;
            if(trial==1)key(VK_DOWN);
        }
        key(VK_RETURN);waitForEvents(100);
        if(trial==0 && (level(w.key)!=5||!pinned(h)))return 67;
        if(trial==1 && level(w.key)!=4)return 68;
        if(trial==2 && (!GetPropW(h,L"TestOriginalCommand")||level(w.key)!=4))return 69;
        if(GetMenuItemCount(root)!=before+1 || !(GetMenuState(sub,5-level(w.key),MF_BYPOSITION)&MF_CHECKED))return 72;
    }
    // Exercise mouse release in the live foreign submenu. Cancel the menu afterwards
    // so keyboard invocation notifications cannot make this test pass by accident.
    openPanel();pump();
    for(int n:{1,5,2,4,3}){
        PostMessageW(h,WM_APP+99,1,0);waitForEvents(150);
        auto key=[h](int k){
            PostMessageW(h,WM_KEYDOWN,k,1);PostMessageW(h,WM_KEYUP,k,0xc0000001);
            waitForEvents(65);
        };
        key(VK_UP);key(VK_RIGHT);
        RECT r;
        if(!GetMenuItemRect(nullptr,sub,5-n,&r))return 90+n;
        POINT pt={(r.left+r.right)/2,(r.top+r.bottom)/2};
        if(!isMenuWindow(WindowFromPoint(pt)))return 100+n;
        if(choiceAt(sub,pt)!=n)return 110+n;
        observeFrame(WM_LBUTTONDOWN,pt);
        menuRelease(pt);
        PostMessageW(h,WM_CANCELMODE,0,0);
        waitForEvents(110);
        if(level(w.key)!=n || pinned(h)!=(n>=4))return 120+n;
        if(rows.size()!=1||rows.front().rank!=n)return 130+n;
        wchar_t label[80]={};
        GetMenuStringW(root,before,label,80,MF_BYPOSITION);
        if(menuLabel(n)!=label)return 160+n;
        if(!(GetMenuState(sub,5-n,MF_BYPOSITION)&MF_CHECKED))return 140+n;
        rules.clear();load();
        if(level(w.key)!=n)return 150+n;
    }
    DestroyWindow(panel);
    stopMenus();releaseAll();
    if(GetMenuItemCount(root)!=before||GetMenuItemID(root,before-1)!=0xe000)return 70;
    PostMessageW(h,WM_CLOSE,0,0);return 0;
}
static LRESULT CALLBACK hostTestProc(HWND h,UINT m,WPARAM wp,LPARAM lp){
    if(m==WM_APP+99){
        SetForegroundWindow(h);
        if(wp==1){
            RECT r;GetWindowRect(h,&r);
            // Request the original title-bar context menu directly on the test window.
            SendMessageW(h,WM_CONTEXTMENU,(WPARAM)h,MAKELPARAM(r.left+80,r.top+20));
        }else SendMessageW(h,WM_SYSCOMMAND,SC_KEYMENU,VK_SPACE);
        return 0;
    }
    if(m==WM_SYSCOMMAND && wp==0xe000){SetPropW(h,L"TestOriginalCommand",(HANDLE)1);return 0;}
    if(m==WM_TIMER){EndMenu();PostMessageW(h,WM_CLOSE,0,0);return 0;}
    if(m==WM_DESTROY){PostQuitMessage(0);return 0;}
    return DefWindowProcW(h,m,wp,lp);
}
static int menuHost(){
    WNDCLASSW wc={};wc.lpfnWndProc=hostTestProc;wc.hInstance=instance;wc.lpszClassName=L"LayersOriginalMenuTest";
    RegisterClassW(&wc);
    HWND h=CreateWindowW(wc.lpszClassName,L"Native menu test",WS_OVERLAPPEDWINDOW,100,100,470,270,nullptr,nullptr,instance,nullptr);
    if(!h)return 71;
    AppendMenuW(GetSystemMenu(h,FALSE),MF_STRING,0xe000,L"Existing (&Z)");
    ShowWindow(h,SW_SHOW);ShowWindow(h,SW_SHOW);SetTimer(h,1,13500,nullptr);
    MSG msg;while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    return 0;
}
#include "verify-frame.h"
static int checks(const wchar_t* args){
    if(!wcscmp(args,L"--frame-check"))return checkFrames();
    if(!wcscmp(args,L"--menu-host"))return menuHost();
    if(!wcscmp(args,L"--idle")){
        // Observe discovery costs with no rules or real window adjustments.
        measuring=true;testing=false;scan();watch();
        tray.cbSize=sizeof(tray);tray.hWnd=owner;tray.uID=1;tray.uFlags=NIF_ICON|NIF_TIP;
        tray.hIcon=LoadIconW(nullptr,IDI_APPLICATION);lstrcpyW(tray.szTip,L"WindowRank · 性能测试");
        Shell_NotifyIconW(NIM_ADD,&tray);
        DWORD start=GetTickCount();int phase=0;
        while(GetTickCount()-start<18000){
            DWORD ms=GetTickCount()-start;
            if(!phase && ms>6000){openPanel();if(!IsWindowVisible(panel)||!mouseHook)return 51;phase=1;}
            if(phase==1 && ms>9500){if(panel)DestroyWindow(panel);phase=2;}
            MsgWaitForMultipleObjects(0,nullptr,FALSE,200,QS_ALLINPUT);pump();
        }
        shutdown();
        return 0;
    }
    wchar_t temp[MAX_PATH],file[MAX_PATH];
    if(!GetTempPathW(MAX_PATH,temp)||!GetTempFileNameW(temp,L"wlt",0,file))return 6;
    config=file;
    if(!wcscmp(args,L"--menu-test")){
        int code=otherProcessTest();stopMenus();releaseAll();DeleteFileW(file);return code;
    }
    if(!wcscmp(args,L"--preview")){
        const wchar_t* apps[]={L"ChatGPT",L"chrome",L"chrome",L"Code",L"explorer",L"explorer",L"WeChat"};
        const wchar_t* titles[]={L"WindowRank插件",L"项目看板 - Google Chrome",L"视频播放 - Google Chrome",L"engine.h - Visual Studio Code",L"下载",L"项目文件",L"微信"};
        int ranks[]={3,5,2,4,3,1,3};
        for(int i=0;i<7;++i)rules[slotKey(apps[i],i&&wstring(apps[i-1])==apps[i]?2:1)]=ranks[i];
        openPanel();
        for(size_t i=0;i<rows.size();++i){rows[i].title=titles[i];rows[i].h=owner;}
        pump();Sleep(300);
        HDC dc=GetDC(panel),mem=CreateCompatibleDC(dc);
        int w=px(width),h=px(height);
        BITMAPINFO info={};auto& bi=info.bmiHeader;bi.biSize=40;bi.biWidth=w;bi.biHeight=h;bi.biPlanes=1;bi.biBitCount=32;
        void* bits=nullptr;HBITMAP bm=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        auto old=SelectObject(mem,bm);paint(mem);GdiFlush();
        BITMAPFILEHEADER fh={};fh.bfType=0x4d42;fh.bfOffBits=sizeof(fh)+40;fh.bfSize=fh.bfOffBits+w*h*4;
        FILE* f=_wfopen(L"preview.bmp",L"wb");if(!f)return 7;
        fwrite(&fh,1,sizeof fh,f);fwrite(&bi,1,40,f);fwrite(bits,1,w*h*4,f);fclose(f);
        SelectObject(mem,old);DeleteObject(bm);DeleteDC(mem);ReleaseDC(panel,dc);
        DestroyWindow(panel);DeleteFileW(file);return 0;
    }
    WNDCLASSW wc={};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=instance;wc.lpszClassName=L"LayersTestApp";RegisterClassW(&wc);
    HWND a[5];DWORD pid=GetCurrentProcessId();
    for(int i=0;i<5;i++){
        a[i]=CreateWindowExW(0,L"LayersTestApp",L"Layers Test",WS_OVERLAPPEDWINDOW|WS_VISIBLE,80,110,450,180,nullptr,nullptr,instance,nullptr);
        if(!a[i])return 8;
        ShowWindow(a[i],SW_SHOWNOACTIVATE);
        if(!IsWindowVisible(a[i]))return 40+i;
        Window w={a[i],pid,GetCurrentThreadId(),L"同一程序",L"",false,false,0,L""};
        assignSlot(w);if(w.slot!=i+1)return 24;
        windows[a[i]]=w;rules[w.key]=5-i;
    }
    for(int pass=0;pass<2;++pass){
        apply();auto list=ordered();if(list.size()!=5)return 90+int(list.size());
        int n=5;for(auto w:list)if(level(w->key)!=n--)return 10;
        for(auto& r:rules)r.second=6-r.second;
    }
    apply();
    // Two interleaved pairs in the ordinary band must keep their relative order.
    for(int i=0;i<5;++i)rules[windows[a[i]].key]=i%2?2:1;
    apply();
    for(int i=4;i>=0;--i)if(!moveTo(a[i],HWND_TOP))return 112;
    apply();
    const int expected[]={1,3,0,2,4};
    auto grouped=ordered();
    if(grouped.size()!=5)return 113;
    for(int i=0;i<5;++i){
        if(grouped[i]->h!=a[expected[i]])return 114;
        rules[windows[a[i]].key]=5-i;
    }
    apply();
    HWND low=a[4];
    POINT clickPoint={100,160};
    observeFrame(WM_LBUTTONDOWN,clickPoint);
    pump();
    if(pinned(low)||ordered().back()->h!=low)return 11;
    menuRelease(clickPoint);pump();
    if(pinned(low)||ordered().back()->h!=low)return 12;
    setLevel(windows[low].key,4);rules.clear();load();if(level(windows[low].key)!=4)return 13;
    std::swap(windows[a[0]].slot,windows[low].slot);
    std::swap(windows[a[0]].key,windows[low].key);
    reclaimSlots();
    if(windows[low].slot!=5||windows[a[0]].slot!=1||level(windows[low].key)!=4)return 31;
    HMENU root=GetSystemMenu(low,FALSE);
    AppendMenuW(root,MF_STRING,0xe000,L"Existing (&Z)");
    int before=GetMenuItemCount(root);
    if(!startMenus())return 14;
    syncMenus();syncMenus();
    if(extensions.size()!=5 || GetMenuItemCount(root)!=before+1)return 20;
    HMENU sub=GetSubMenu(root,before);
    if(!sub||GetMenuItemCount(sub)!=5||GetMenuItemID(sub,4)==0xe000)return 21;
    if(!(GetMenuState(sub,1,MF_BYPOSITION)&MF_CHECKED))return 22;
    setLevel(windows[low].key,2);
    if(!(GetMenuState(sub,3,MF_BYPOSITION)&MF_CHECKED))return 34;
    setLevel(windows[low].key,4);
    toggle();
    if(GetMenuItemCount(root)!=before||GetMenuItemID(root,before-1)!=0xe000)return 35;
    toggle();stopMenus();
    if(GetMenuItemCount(root)!=before||GetMenuItemID(root,before-1)!=0xe000)return 36;
    openPanel();pump();
    if(!panel||rows.size()!=5 || at(px(266),px(firstY+rowH/2))!=11)return 15;
    if(at(px(472),px(20))!=-1||at(px(85),px(height-12))!=-1)return 32;
    for(int i=0;i<5;++i)for(int n=1;n<=5;++n)
        if(at(px(270+59*(n-1)),px(firstY+i*rowH+24))!=(i+1)*10+n)return 33;
    focusWindow(a[3]);if(focusRow!=3)return 37;
    click(11);if(level(rows[0].key)!=1)return 16;
    if(rows[0].app!=rows[1].app||rows[0].key==rows[1].key||rows[1].rank!=4||!pinned(a[1])||pinned(a[0]))return 25;
    SetWindowTextW(a[1],L"更换标题");refreshPanel();
    if(rows[1].title!=L"更换标题" || rows[1].rank!=4 || rows[0].rank!=1)return 26;
    click(23);
    if(rows[1].rank!=3||rows[0].rank!=1||pinned(a[1]))return 27;
    rules.clear();load();if(level(windows[a[0]].key)!=1||level(windows[a[1]].key)!=3||level(windows[low].key)!=4)return 28;
    DestroyWindow(a[0]);windows.erase(a[0]);refreshPanel();
    if(rows[0].h!=a[1]||rows[0].slot!=2||rows[0].rank!=3)return 29;
    Window replacement={};replacement.app=L"同一程序";assignSlot(replacement);
    if(replacement.slot!=1||level(replacement.key)!=1)return 30;
    DestroyWindow(panel);if(panel||!rows.empty()||fonts[0])return 17;
    DWORD gdi=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    for(int i=0;i<12;++i){
        panel=CreateWindowExW(0,L"LayersNativePanel",L"Test",WS_POPUP,0,0,px(width),px(height),nullptr,nullptr,instance,nullptr);
        refreshPanel();HDC dc=GetDC(panel);paint(dc);ReleaseDC(panel,dc);DestroyWindow(panel);
    }
    if(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)>gdi+2)return 23;
    toggle();for(auto h:a)if(IsWindow(h)&&pinned(h))return 18;
    rules.clear();load();if(enabled)return 19;
    for(auto h:a)if(IsWindow(h))DestroyWindow(h);
    DeleteFileW(file);return 0;
}
