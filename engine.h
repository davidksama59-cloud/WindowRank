struct IgnoreCase {
    bool operator()(const wstring& a,const wstring& b)const{return _wcsicmp(a.c_str(),b.c_str())<0;}
};
struct Window {
    HWND h;
    DWORD pid,tid;
    wstring app,path;
    bool changed,original;
    int slot;
    wstring key;
    bool valid()const{
        DWORD id=0;
        return tid && GetWindowThreadProcessId(h,&id)==tid && id==pid;
    }
};
static HINSTANCE instance;
static HWND owner,panel;
static bool enabled=true,failed=false,saveFailed=false;
#ifdef LAYERS_TEST
static bool testing=false,measuring=false;
#else
static constexpr bool testing=false,measuring=false;
#endif
static HHOOK mouseHook;
static DWORD ourPid=GetCurrentProcessId();
static map<HWND,Window> windows;
static map<wstring,int,IgnoreCase> rules;
static wstring config,exe;
// One-shot hints let surviving windows reclaim their numbers after restarting the utility.
struct Hint { DWORD pid,tid; int slot; wstring app; };
static map<HWND,Hint> hints;
static const wchar_t* labels[]={L"",L"最低",L"较低",L"默认",L"较高",L"最高"};
static int level(const wstring& app){
    auto it=rules.find(app);return it==rules.end()?3:it->second;
}
static wstring slotKey(const wstring& app,int slot){
    if(slot==1)return app; // The legacy program rule is the first window.
    wchar_t suffix[24];swprintf(suffix,24,L"|%d",slot);
    return app+suffix;
}
static void assignSlot(Window& w){
    int slot=1;
    for(;;++slot){
        bool taken=false;
        for(const auto& e:windows)if(e.second.slot==slot&&!_wcsicmp(e.second.app.c_str(),w.app.c_str())){taken=true;break;}
        if(!taken)break;
    }
    w.slot=slot;w.key=slotKey(w.app,slot);
}
static void reclaimSlots(){
    if(hints.empty())return;
    for(auto& e:windows){e.second.slot=0;e.second.key.clear();}
    for(auto& e:windows){
        auto i=hints.find(e.first);
        if(i==hints.end())continue;
        const Hint& hint=i->second;
        Window& w=e.second;
        if(w.pid!=hint.pid||w.tid!=hint.tid||_wcsicmp(w.app.c_str(),hint.app.c_str()))continue;
        wstring key=slotKey(w.app,hint.slot);
        bool used=false;
        for(auto& other:windows)if(!_wcsicmp(key.c_str(),other.second.key.c_str())){used=true;break;}
        if(!used){w.slot=hint.slot;w.key=key;}
    }
    for(auto& e:windows)if(!e.second.slot)assignSlot(e.second);
    hints.clear();
}
static void load(){
    hints.clear();
    FILE* f=_wfopen(config.c_str(),L"rb");if(!f)return;
    char line[4096];bool first=true;
    while(fgets(line,sizeof line,f)){
        wchar_t value[4096];
        line[strcspn(line,"\r\n")]=0;
        if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,line,-1,value,4096))continue;
        if(first){enabled=_wcsicmp(value+(value[0]==0xfeff),L"False")!=0;first=false;continue;}
        if(value[0]==L'@'){
            unsigned long id=0,pid=0,tid=0;int slot=0,offset=0;
            if(swscanf(value,L"@%lu %lu %lu %d %n",&id,&pid,&tid,&slot,&offset)==4 &&
               offset>0 && value[offset] && slot>0 && slot<=65535)
                hints[(HWND)(UINT_PTR)id]=Hint{pid,tid,slot,value+offset};
            continue;
        }
        if(value[0]>=L'1'&&value[0]<=L'5'&&value[1]==L' '&&value[2])rules[value+2]=value[0]-L'0';
    }
    fclose(f);
}
static bool save(){
    wstring tmp=config+L".native.tmp";
    wstring lines=enabled?L"\xfeff" L"True\r\n":L"\xfeff" L"False\r\n";
    for(const auto& r:rules){lines.push_back(wchar_t(L'0'+r.second));lines+=L" "+r.first+L"\r\n";}
    for(const auto& e:windows){
        const Window& w=e.second;
        if(!w.valid())continue;
        if(level(w.key)==3){
            bool sibling=false;
            for(const auto& other:windows)
                if(!_wcsicmp(w.app.c_str(),other.second.app.c_str())&&level(other.second.key)!=3){sibling=true;break;}
            if(!sibling)continue;
        }
        wchar_t hint[96];
        swprintf(hint,96,L"@%lu %lu %lu %d ",(unsigned long)(UINT_PTR)w.h,w.pid,w.tid,w.slot);
        lines+=wstring(hint)+w.app+L"\r\n";
    }
    int count=WideCharToMultiByte(CP_UTF8,0,lines.c_str(),-1,nullptr,0,nullptr,nullptr);
    if(count<=1)return false;
    vector<char> bytes(count);
    WideCharToMultiByte(CP_UTF8,0,lines.c_str(),-1,bytes.data(),count,nullptr,nullptr);
    FILE* f=_wfopen(tmp.c_str(),L"wb");if(!f)return false;
    bool ok=fwrite(bytes.data(),1,count-1,f)==size_t(count-1);
    if(fclose(f))ok=false;
    return ok && MoveFileExW(tmp.c_str(),config.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
static bool visible(HWND h){
    DWORD c=0;
    return IsWindowVisible(h) && (FAILED(DwmGetWindowAttribute(h,14,&c,sizeof c)) || !c);
}
static bool candidate(HWND h){
    DWORD p=0;
    if(!GetWindowThreadProcessId(h,&p)||p==ourPid||h==GetShellWindow())return false;
    LONG ex=GetWindowLongW(h,GWL_EXSTYLE);
    return !(ex&(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE)) && !(GetWindowLongW(h,GWL_STYLE)&WS_CHILD)
        && (!GetWindow(h,GW_OWNER)||(ex&WS_EX_APPWINDOW));
}
static bool pinned(HWND h){return (GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;}
static bool moveTo(HWND h,HWND after){
    return SetWindowPos(h,after,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER)!=FALSE;
}
static bool pin(HWND h,bool on){return pinned(h)==on || moveTo(h,on?HWND_TOPMOST:HWND_NOTOPMOST);}
static void restore(Window& w){
    if(w.changed && w.valid()){
        if(pin(w.h,w.original))w.changed=false;else failed=true;
    }
}
static bool active(const Window& w){return w.valid()&&!IsIconic(w.h)&&visible(w.h);}
static void refreshPanel();
static BOOL CALLBACK discover(HWND h,LPARAM){
    if(windows.count(h)||!IsWindowVisible(h)||!candidate(h)||!visible(h))return TRUE;
    if(!GetWindowTextLengthW(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)!=WS_CAPTION)return TRUE;
    Window w={};w.h=h;w.tid=GetWindowThreadProcessId(h,&w.pid);
    HANDLE proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,w.pid);
    if(!proc)return TRUE;
    wchar_t path[4096];DWORD len=4096;
    if(QueryFullProcessImageNameW(proc,0,path,&len)){
        w.path.assign(path,len);
        w.app=w.path.substr(w.path.find_last_of(L"\\/")+1);
        if(w.app.size()>4 && !_wcsicmp(w.app.c_str()+w.app.size()-4,L".exe"))w.app.resize(w.app.size()-4);
        assignSlot(w);windows.emplace(h,std::move(w));
    }
    CloseHandle(proc);return TRUE;
}
#ifdef LAYERS_TEST
static BOOL CALLBACK collect(HWND h,LPARAM data){
    auto it=windows.find(h);
    if(it!=windows.end() && active(it->second))reinterpret_cast<vector<Window*>*>(data)->push_back(&it->second);
    return TRUE;
}
static vector<Window*> ordered(){
    vector<Window*> v;v.reserve(windows.size());EnumWindows(collect,(LPARAM)&v);return v;
}
#endif
// Keep the current Z order within each level. Each window is visited once per pass.
struct RankedWindow {HWND h;size_t index;};
struct OrderBuffer {
    vector<RankedWindow> levels[2][5];
    size_t count;
    void reset(){
        count=0;
        for(auto& band:levels)for(auto& bucket:band)bucket.clear();
    }
};
static BOOL CALLBACK groupWindow(HWND h,LPARAM param){
    auto it=windows.find(h);
    if(it==windows.end()||!active(it->second))return TRUE;
    auto& order=*reinterpret_cast<OrderBuffer*>(param);
    auto& bucket=order.levels[pinned(h)?1:0][level(it->second.key)-1];
    bucket.push_back({h,order.count++});
    return TRUE;
}
static OrderBuffer order;
static void apply(){
    if(!enabled)return;
    failed=false;
    bool needsOrder=false;
    for(auto& entry:windows){
        Window& w=entry.second;
        int n=level(w.key);
        if(n==3){restore(w);continue;}
        if(!active(w))continue;
        needsOrder=true;
        bool old=pinned(w.h);
        if(old==(n>=4))continue;
        if(!w.changed)w.original=old;
        if(pin(w.h,n>=4))w.changed=true;else failed=true;
    }
    if(!needsOrder)return;
    order.reset();
    EnumWindows(groupWindow,reinterpret_cast<LPARAM>(&order));
    for(auto& band:order.levels){
        HWND prev=nullptr;
        size_t furthest=0;
        for(int n=4;n>=0;--n)for(const auto& w:band[n]){
            // A window above the last placed one has to move behind it.
            if(prev && w.index<furthest){
                if(!moveTo(w.h,prev)){failed=true;continue;}
            }else furthest=w.index;
            prev=w.h;
        }
    }
}
static void syncMenus();
static void scan(){
    if(!testing){
        for(auto i=windows.begin();i!=windows.end();){
            if(!i->second.valid()||!candidate(i->first)){
                restore(i->second);i=windows.erase(i);
            }else ++i;
        }
        EnumWindows(discover,0);reclaimSlots();
    }
    apply();syncMenus();if(panel)refreshPanel();
}
static void setLevel(const wstring& name,int n){
    if(n<1||n>5)return;
    wstring key=name;
    if(n==3)rules.erase(key);else rules[key]=n;
    apply();syncMenus();saveFailed=!save();
    if(panel)refreshPanel();
    if(saveFailed)MessageBoxW(panel,L"无法保存优先级，请检查配置目录的写入权限。",L"WindowRank",MB_ICONWARNING);
}
static void releaseAll(){

    for(auto& e:windows)restore(e.second);
}
static void toggle(){
    enabled=!enabled;if(!enabled)releaseAll();
    saveFailed=!save();scan();
}
