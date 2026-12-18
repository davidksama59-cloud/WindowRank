// Integrate with the existing Win32 system menu. Never recreate it or relay its commands.
struct Extension {
    HMENU root,sub;
    DWORD tid;
    UINT base;
    int rank;
};
static map<HWND,Extension> extensions;
static map<DWORD,HWND> menuOwners;
static HWINEVENTHOOK menuLife,invoked;
static const DWORD invokedEvent=0x8013; // EVENT_OBJECT_INVOKED
static int position(HMENU parent,HMENU sub){
    for(int i=GetMenuItemCount(parent)-1;i>=0;--i)if(GetSubMenu(parent,i)==sub)return i;
    return -1;
}
static bool owned(const Extension& ex){
    MENUINFO info={};info.cbSize=sizeof info;info.fMask=MIM_MENUDATA;
    return IsMenu(ex.sub) && GetMenuInfo(ex.sub,&info) && info.dwMenuData==(ULONG_PTR)owner;
}
static void detach(const Extension& ex){
    if(!owned(ex))return;
    int pos=position(ex.root,ex.sub);
    if(pos<0 || RemoveMenu(ex.root,pos,MF_BYPOSITION))DestroyMenu(ex.sub);
}
static UINT availableBase(HMENU root){
    // WM_SYSCOMMAND reserves the low four bits and values >= 0xf000.
    for(UINT base=0xe000;base>=0x1000;base-=0x100){
        bool free=true;
        for(UINT i=0;i<5 && free;++i)
            for(UINT j=0;j<16;++j)
                if(GetMenuState(root,base+16*i+j,MF_BYCOMMAND)!=UINT(-1)){free=false;break;}
        if(free)return base;
    }
    return 0;
}
static wstring menuLabel(int rank){
    return L"WindowRank    "+number(rank)+L" · "+labels[rank];
}
static bool extendMenu(const Window& w,HMENU root,Extension& result){
    UINT base=availableBase(root);
    if(!base)return false;
    HMENU sub=CreatePopupMenu();if(!sub)return false;
    MENUINFO info={};info.cbSize=sizeof info;info.fMask=MIM_MENUDATA;info.dwMenuData=(ULONG_PTR)owner;
    bool ok=SetMenuInfo(sub,&info)!=FALSE;
    for(int n=5;n>=1&&ok;--n)
        ok=AppendMenuW(sub,MF_STRING,base+(n-1)*16,(L"&"+number(n)+L"    "+labels[n]).c_str())!=FALSE;
    int rank=level(w.key);
    if(ok)ok=CheckMenuRadioItem(sub,0,4,5-rank,MF_BYPOSITION)!=FALSE;
    // Append at the end to keep every pre-existing position and mnemonic unchanged.
    if(!ok || !AppendMenuW(root,MF_POPUP,(UINT_PTR)sub,menuLabel(rank).c_str())){
        DestroyMenu(sub);return false;
    }
    result=Extension{root,sub,w.tid,base,rank};
    return true;
}
static void attach(const Window& w,HMENU root){
    Extension ex={};
    if(extendMenu(w,root,ex))extensions[w.h]=ex;
}
static void syncMenus(){
    if(!menuLife||!invoked)return;
    for(auto it=extensions.begin();it!=extensions.end();){
        auto win=windows.find(it->first);
        const auto& ex=it->second;
        if(!enabled || win==windows.end() || !win->second.valid() || win->second.tid!=ex.tid ||
           !owned(ex) || !IsMenu(ex.root) || GetSystemMenu(it->first,FALSE)!=ex.root || position(ex.root,ex.sub)<0){
            detach(ex);it=extensions.erase(it);
        }else ++it;
    }
    if(!enabled){menuOwners.clear();return;}
    for(const auto& pair:windows){
        const auto& w=pair.second;
        if(!w.valid())continue;
        auto it=extensions.find(w.h);
        if(it!=extensions.end()){
            auto& ex=it->second;
            int n=level(w.key);
            if(n!=ex.rank && CheckMenuRadioItem(ex.sub,0,4,5-n,MF_BYPOSITION)){
                int pos=position(ex.root,ex.sub);
                wstring label=menuLabel(n);
                MENUITEMINFOW item={};item.cbSize=sizeof item;item.fMask=MIIM_STRING;item.dwTypeData=&label[0];
                if(pos>=0 && SetMenuItemInfoW(ex.root,UINT(pos),TRUE,&item))ex.rank=n;
            }
            continue;
        }
        HMENU root=GetSystemMenu(w.h,FALSE);
        if(root && GetMenuItemCount(root)>0)attach(w,root);
    }
}
static void commitChoice(const Window& w,int n){
    if(!enabled||closing||!w.valid()||n<1||n>5)return;
    // Mouse and keyboard notifications can both report the same command.
    if(level(w.key)!=n || saveFailed)setLevel(w.key,n);
    else {apply();syncMenus();if(panel)refreshPanel();}
}
static void cancelFrame();
static void CALLBACK menuEvent(HWINEVENTHOOK,DWORD type,HWND h,LONG obj,LONG child,DWORD tid,DWORD){
    if(closing)return;
    if(type==EVENT_SYSTEM_MENUEND){menuOwners.erase(tid);return;}
    if(!enabled)return;
    if(type==EVENT_SYSTEM_MENUSTART){
        cancelFrame();
        menuOwners.erase(tid);
        if(obj==OBJID_SYSMENU && extensions.count(h))menuOwners[tid]=h;
        return;
    }
    // Windows reports the invoked command on the popup HWND, not the app HWND.
    if(type!=invokedEvent || obj!=OBJID_SYSMENU)return;
    auto activeMenu=menuOwners.find(tid);if(activeMenu==menuOwners.end())return;
    HWND target=activeMenu->second;
    auto it=extensions.find(target);auto win=windows.find(target);
    if(it==extensions.end()||win==windows.end()||!win->second.valid())return;
    const Extension& ex=it->second;
    UINT offset=UINT(child)-ex.base;
    if(ex.tid!=tid || offset>64 || offset%16 || !owned(ex) || position(ex.root,ex.sub)<0)return;
    int n=1+int(offset/16);
    if(GetMenuItemID(ex.sub,5-n)!=UINT(child))return;
    menuOwners.erase(activeMenu);
    commitChoice(win->second,n);
}
static bool startMenus(){
    menuLife=SetWinEventHook(EVENT_SYSTEM_MENUSTART,EVENT_SYSTEM_MENUEND,nullptr,menuEvent,0,0,WINEVENT_OUTOFCONTEXT);
    invoked=SetWinEventHook(invokedEvent,invokedEvent,nullptr,menuEvent,0,0,WINEVENT_OUTOFCONTEXT);
    return menuLife && invoked;
}
static void stopMenus(){
    if(menuLife)UnhookWinEvent(menuLife);
    if(invoked)UnhookWinEvent(invoked);
    menuLife=invoked=nullptr;
    for(const auto& e:extensions)detach(e.second);
    extensions.clear();menuOwners.clear();
}
