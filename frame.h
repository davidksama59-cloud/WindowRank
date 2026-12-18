static HWND captionDown,delayedFrame;
static POINT delayedPoint;
static bool trackingFrame=false;
static HMENU trackingSub;
static int clickedLevel;

// A mouse selection may close a system menu without an OBJID_SYSMENU invocation.
// Accept only the five actual item rectangles in a visible submenu we added.
static int choiceAt(HMENU sub,POINT pt){
    RECT r;
    if(!sub||!GetMenuItemRect(nullptr,sub,0,&r))return 0;
    for(int i=0;i<5;i++){
        if(i && !GetMenuItemRect(nullptr,sub,i,&r))return 0;
        if(PtInRect(&r,pt))return 5-i;
    }
    return 0;
}
static bool isMenuWindow(HWND hit){
    wchar_t cls[24]={};
    return hit && GetClassNameW(hit,cls,24) && !wcscmp(cls,L"#32768");
}
static void menuRelease(POINT pt){
    HWND hit=WindowFromPoint(pt);
    if(!isMenuWindow(hit))return;
    if(trackingFrame){
        clickedLevel=choiceAt(trackingSub,pt);
        return;
    }
    if(measuring||!enabled||closing)return;
    DWORD tid=GetWindowThreadProcessId(hit,nullptr);
    for(const auto& pair:extensions){
        const Extension& ex=pair.second;
        if(ex.tid!=tid)continue;
        int n=choiceAt(ex.sub,pt);
        if(!n||!owned(ex)||GetMenuItemID(ex.sub,5-n)!=ex.base+16u*(n-1))continue;
        PostMessageW(owner,MENU_CHOICE,n,(LPARAM)pair.first);
        break;
    }
}
static int checkedLevel=0;
static HMENU checkRoot,checkSub;
static UINT_PTR const frameTimer=4;
static HWND rootAt(POINT pt){return GetAncestor(WindowFromPoint(pt),GA_ROOT);}
// Accept only actual drag zones. A WinUI title strip may own its own hit test.
static bool dragZone(HWND h,POINT pt){
    DWORD_PTR hit=0;
    return SendMessageTimeoutW(h,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y),
        SMTO_BLOCK|SMTO_ABORTIFHUNG,20,&hit)&&hit==HTCAPTION;
}
static HWND titleStrip(HWND h){
    return FindWindowExW(h,nullptr,L"TITLE_BAR_SCAFFOLDING_WINDOW_CLASS",nullptr);
}
static bool frameHit(HWND h,POINT pt){
    auto i=windows.find(h);
    if(i==windows.end()||!active(i->second)||!IsWindowEnabled(h))return false;
    HWND strip=titleStrip(h);RECT r;
    if(strip && IsWindowVisible(strip)&&GetWindowRect(strip,&r)&&PtInRect(&r,pt))
        return dragZone(strip,pt);
    if(dragZone(h,pt))return true;
    HWND child=WindowFromPoint(pt);
    return child && child!=h && GetAncestor(child,GA_ROOT)==h && dragZone(child,pt);
}
static bool busyMenu(DWORD tid){
    GUITHREADINFO info={};info.cbSize=sizeof info;
    return GetGUIThreadInfo(tid,&info) && (info.hwndMenuOwner||info.hwndCapture||
        (info.flags&(GUI_INMENUMODE|GUI_POPUPMENUMODE|GUI_SYSTEMMENUMODE|GUI_INMOVESIZE)));
}
static void cancelFrame(){
    delayedFrame=captionDown=nullptr;KillTimer(owner,frameTimer);
}
static void observeFrame(UINT msg,POINT pt){
    if(msg!=WM_RBUTTONUP)cancelFrame();
    if(trackingFrame){
        if(msg==WM_LBUTTONDOWN||msg==WM_RBUTTONDOWN){
            HWND hit=WindowFromPoint(pt);
            if(!isMenuWindow(hit))EndMenu();
        }
        return;
    }
    if(msg==WM_RBUTTONDOWN && GetAsyncKeyState(VK_SHIFT)>=0){
        HWND h=rootAt(pt);
        if(frameHit(h,pt)&&!busyMenu(0))captionDown=h;
    }else if(msg==WM_RBUTTONUP && captionDown){
        HWND h=captionDown;captionDown=nullptr;
        if(h==rootAt(pt)&&GetAsyncKeyState(VK_SHIFT)>=0){
            delayedFrame=h;delayedPoint=pt;
            SetTimer(owner,frameTimer,115,nullptr);
        }
    }
}
static void displayFrame(HWND h,POINT pt){
    if(!enabled||closing||trackingFrame||!frameHit(h,pt))return;
    auto found=windows.find(h);if(found==windows.end())return;
    Window w=found->second;
    if(busyMenu(0)||busyMenu(w.tid))return;
    HMENU root=GetSystemMenu(h,FALSE);
    Extension ex={};
    bool temporary=!root||!IsMenu(root)||GetMenuItemCount(root)<=0;
    if(temporary){
        // Never reset the foreign window's menu. Borrow a clean system menu from our hidden host.
        HMENU standard=GetSystemMenu(owner,FALSE);
        if(!standard||!extendMenu(w,standard,ex))return;
    }else{
        auto ei=extensions.find(h);
        if(ei==extensions.end())return;
        ex=ei->second;
        if(!owned(ex)||root!=ex.root||position(ex.root,ex.sub)<0)return;
    }
    // Preserve disabled commands on standard application menus.
    bool prepare=temporary || !(GetWindowLongW(h,GWL_STYLE)&WS_SYSMENU);
    const UINT commands[]={SC_RESTORE,SC_MOVE,SC_SIZE,SC_MINIMIZE,SC_MAXIMIZE};
    bool maxed=IsZoomed(h);LONG style=GetWindowLongW(h,GWL_STYLE);
    bool allow[]={maxed,!maxed,!maxed&&bool(style&WS_THICKFRAME),bool(style&WS_MINIMIZEBOX),!maxed&&bool(style&WS_MAXIMIZEBOX)};
    UINT previous[5];
    for(int i=0;i<5;i++)previous[i]=prepare?EnableMenuItem(ex.root,commands[i],MF_BYCOMMAND|(allow[i]?MF_ENABLED:MF_GRAYED)):UINT(-1);
    if(testing){checkRoot=ex.root;checkSub=ex.sub;}
    clickedLevel=0;trackingSub=ex.sub;trackingFrame=true;
    SetForegroundWindow(owner);
    UINT id=TrackPopupMenuEx(ex.root,TPM_RETURNCMD|TPM_NONOTIFY,pt.x,pt.y+4,owner,nullptr);
    PostMessageW(owner,WM_NULL,0,0);
    trackingFrame=false;trackingSub=nullptr;
    if(!id && clickedLevel)id=ex.base+16u*(clickedLevel-1);
    if(IsMenu(ex.root))for(int i=0;i<5;i++)if(previous[i]!=UINT(-1))
        EnableMenuItem(ex.root,commands[i],MF_BYCOMMAND|(previous[i]&3));
    UINT offset=id-ex.base;
    bool selected=owned(ex)&&offset<=64 && !(offset%16) && GetMenuItemID(ex.sub,4-offset/16)==id;
    if(temporary)detach(ex);
    if(!w.valid()||closing||!id||!enabled)return;
    if(selected){
        if(testing)checkedLevel=1+int(offset/16);else commitChoice(w,1+int(offset/16));
    }else if(!testing && IsMenu(ex.root) && GetMenuState(ex.root,id,MF_BYCOMMAND)!=UINT(-1)){
        SetForegroundWindow(h);
        PostMessageW(h,WM_SYSCOMMAND,id,MAKELPARAM(pt.x,pt.y));
    }
}
static void openDelayed(){
    HWND h=delayedFrame;POINT pt=delayedPoint;
    cancelFrame();
    if(h && h==rootAt(pt))displayFrame(h,pt);
}
