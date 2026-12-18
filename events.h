static const UINT TRAY=WM_APP+1,OPEN=WM_APP+2,MENU_CHOICE=WM_APP+6;
static HWINEVENTHOOK hooks[3]={};
static NOTIFYICONDATAW tray={};
static UINT shellRestart;
static bool pending=false,closing=false;
#include "system-menu.h"

#include "frame.h"
static LRESULT CALLBACK mouse(int code,WPARAM msg,LPARAM data){
    if(!measuring && code>=0 && enabled){
        if(msg==WM_RBUTTONDOWN||msg==WM_RBUTTONUP||msg==WM_LBUTTONDOWN||msg==WM_MBUTTONDOWN)
            observeFrame(UINT(msg),reinterpret_cast<MSLLHOOKSTRUCT*>(data)->pt);
        if(msg==WM_LBUTTONUP)
            menuRelease(reinterpret_cast<MSLLHOOKSTRUCT*>(data)->pt);
    }
    return CallNextHookEx(nullptr,code,msg,data);
}
static void add(HMENU menu,int id,const wchar_t* title){
    AppendMenuW(menu,MF_STRING,id,title);
}
static void trayMenu(){
    HMENU m=CreatePopupMenu();
    add(m,1,L"打开 WindowRank");add(m,2,enabled?L"暂停管理":L"继续管理");
    int mode=startup();
    AppendMenuW(m,mode==1?MF_CHECKED:MF_STRING,4,mode==2?L"用此版本替换原登录启动项":L"登录时启动");
    AppendMenuW(m,MF_SEPARATOR,0,nullptr);add(m,3,L"停止并退出");
    POINT pt;GetCursorPos(&pt);
    SetForegroundWindow(owner);
    int selected=TrackPopupMenuEx(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,pt.x,pt.y,owner,nullptr);
    PostMessageW(owner,WM_NULL,0,0);DestroyMenu(m);
    switch(selected){
        case 1:openPanel();break;
        case 2:toggle();break;
        case 3:PostMessageW(owner,WM_CLOSE,0,0);break;
        case 4:switchStartup();break;
    }
}
static HWND dirty[128];
static unsigned dirtyCount=0;
static bool rescan=false,visibilityChanged=false;
static void CALLBACK changed(HWINEVENTHOOK,DWORD ev,HWND h,LONG obj,LONG child,DWORD,DWORD){
    if(closing || rescan || (!enabled&&!panel) || !h || obj || child)return;
    if(!windows.count(h) && (ev==EVENT_OBJECT_DESTROY||ev==EVENT_OBJECT_HIDE||!candidate(h)))return;
    if(ev==EVENT_OBJECT_SHOW||ev==EVENT_OBJECT_HIDE)visibilityChanged=true;
    for(unsigned i=0;i<dirtyCount;++i)if(dirty[i]==h)return;
    if(dirtyCount==ARRAYSIZE(dirty))rescan=true;
    else dirty[dirtyCount++]=h;
    if(!pending)pending=SetTimer(owner,2,35,nullptr)!=0;
}
static void flushEvents(bool full){
    if(pending)KillTimer(owner,2);
    pending=false;
    HWND batch[ARRAYSIZE(dirty)];
    unsigned count=dirtyCount;
    std::copy_n(dirty,count,batch);
    dirtyCount=0;
    full=full||rescan;
    bool visibility=visibilityChanged;
    rescan=visibilityChanged=false;
    if(closing||(!enabled&&!panel))return;
    if(full){scan();return;}
    if(!count)return;
    bool membership=false;
    // Release stale slots before assigning numbers to newly opened windows.
    for(unsigned i=0;i<count;++i){
        auto it=windows.find(batch[i]);
        if(it!=windows.end()&&(!it->second.valid()||!candidate(batch[i]))){
            restore(it->second);
            windows.erase(it);
            membership=true;
        }
    }
    size_t before=windows.size();
    for(unsigned i=0;i<count;++i)discover(batch[i],0);
    apply();
    if(membership||before!=windows.size()||visibility){
        syncMenus();
        if(panel)refreshPanel();
    }else if(panel){
        for(unsigned i=0;i<count;++i)refreshTitle(batch[i]);
    }
}
static void focusWindow(HWND current){
    if(current==panel)return;
    scan();openPanel();
    for(size_t i=0;i<rows.size();++i)if(rows[i].h==current){
        focusRow=int(i);
        scrollPos=std::max(0,std::min(focusRow-page/2,int(rows.size())-page));
        redraw();break;
    }
}
static void watch(){
    if(!measuring)RegisterHotKey(owner,1,MOD_CONTROL|MOD_SHIFT|MOD_ALT|0x4000,'L');
    if(!measuring)startMenus();
    mouseHook=SetWindowsHookExW(WH_MOUSE_LL,mouse,instance,0);
    DWORD flags=WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS;
    hooks[0]=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,changed,0,0,flags);
    hooks[1]=SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART,EVENT_SYSTEM_MINIMIZEEND,nullptr,changed,0,0,flags);
    hooks[2]=SetWinEventHook(EVENT_OBJECT_DESTROY,EVENT_OBJECT_HIDE,nullptr,changed,0,0,flags);
    SetTimer(owner,1,hooks[0]&&hooks[1]&&hooks[2]?5000:750,nullptr);
}
static void shutdown(){
    if(closing)return;
    closing=true;cancelFrame();EndMenu();stopMenus();
    UnregisterHotKey(owner,1);
    if(mouseHook)UnhookWindowsHookEx(mouseHook);
    for(auto hook:hooks)if(hook)UnhookWinEvent(hook);
    KillTimer(owner,1);KillTimer(owner,2);releaseAll();
    if(panel)DestroyWindow(panel);
    if(!testing)Shell_NotifyIconW(NIM_DELETE,&tray);
}
static LRESULT CALLBACK ownerProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    if(shellRestart && msg==shellRestart){Shell_NotifyIconW(NIM_ADD,&tray);return 0;}
    switch(msg){
    case WM_ACTIVATEAPP:if(!wp && trackingFrame)EndMenu();break;
    case WM_TIMER:
        if(wp==frameTimer){openDelayed();return 0;}

        if(wp==1||wp==2)flushEvents(wp==1);
        return 0;

    case MENU_CHOICE:{
        HWND target=(HWND)lp;
        auto it=windows.find(target);
        if(enabled && !closing && it!=windows.end() && it->second.valid() && wp>=1 && wp<=5)
            commitChoice(it->second,int(wp));
        return 0;}
    case WM_HOTKEY:if(wp==1)focusWindow(GetAncestor(GetForegroundWindow(),GA_ROOT));return 0;
    case OPEN:scan();openPanel();return 0;
    case TRAY:
        if(lp==WM_LBUTTONUP)openPanel();
        else if(lp==WM_RBUTTONUP)trayMenu();
        return 0;
    case WM_ENDSESSION:if(wp)shutdown();return 0;
    case WM_CLOSE:shutdown();DestroyWindow(h);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
