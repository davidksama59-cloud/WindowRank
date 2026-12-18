static const wchar_t runKey[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static wstring command(){return L"\""+exe+L"\" --tray";}
static int startup(){
    wchar_t b[2048]={};DWORD bytes=sizeof b;
    if(RegGetValueW(HKEY_CURRENT_USER,runKey,L"WindowLayers",RRF_RT_REG_SZ,nullptr,b,&bytes))return 0;
    return _wcsicmp(b,command().c_str())?2:1;
}
static void switchStartup(){
    if(testing)return;
    HKEY key=nullptr;LONG result=RegCreateKeyExW(HKEY_CURRENT_USER,runKey,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr);
    if(!result){
        auto cmd=command();
        result=startup()==1?RegDeleteValueW(key,L"WindowLayers"):RegSetValueExW(key,L"WindowLayers",0,REG_SZ,(BYTE*)cmd.c_str(),DWORD((cmd.size()+1)*2));
        RegCloseKey(key);
    }
    if(result)MessageBoxW(panel,L"无法更新登录启动项。",L"WindowRank",MB_ICONWARNING);
}
static int dragOffset=-1;
static int dpi=96,scrollPos=0,focusRow=-1,hover=-1,down=-1;
static const int width=554,firstY=36,rowH=48,page=7,height=firstY+rowH*page;
static int px(int n){return MulDiv(n,dpi,96);}
static RECT box(int x,int y,int w,int h){return RECT{px(x),px(y),px(x+w),px(y+h)};}
static HFONT fonts[3]={};
static const COLORREF ink=RGB(30,42,58),muted=RGB(92,109,124),teal=RGB(0,106,100),
    mint=RGB(223,244,239),paper=RGB(255,255,255),line=RGB(230,235,240),pale=RGB(242,245,248);
struct Row { wstring app,key,title;HWND h;int slot,rank;HICON icon;bool iconTried; };

static vector<Row> rows;
static void resetFonts(){
    for(auto& f:fonts){if(f)DeleteObject(f);f=nullptr;}
}
static void freeRows(){
    for(auto& r:rows)if(r.icon)DestroyIcon(r.icon);
    vector<Row>().swap(rows);
}
static void refreshTitle(HWND h){
    for(auto& row:rows)if(row.h==h){
        wchar_t title[512]={};
        GetWindowTextW(h,title,512);
        if(row.title!=title){
            row.title=title;
            InvalidateRect(panel,nullptr,FALSE);
        }
        break;
    }
}
static void refreshPanel(){
    if(!panel)return;
    vector<Row> next;
    next.reserve(windows.size());
    vector<const wstring*> live;
    if(!rules.empty())live.reserve(windows.size());
    for(const auto& e:windows){
        const Window& w=e.second;
        if(!w.valid())continue;
        if(!rules.empty())live.push_back(&w.key);
        if(!visible(w.h))continue;
        wchar_t title[512]={};
        GetWindowTextW(w.h,title,512);
        next.push_back({w.app,w.key,title,w.h,w.slot,level(w.key),nullptr});
    }

    auto less=[](const wstring* a,const wstring* b){return IgnoreCase{}(*a,*b);};
    std::sort(live.begin(),live.end(),less);
    for(const auto& r:rules){
        if(std::binary_search(live.begin(),live.end(),&r.first,less))continue;
        size_t pos=r.first.find_last_of(L'|');
        int slot=pos==wstring::npos?1:_wtoi(r.first.c_str()+pos+1);
        next.push_back({r.first.substr(0,pos),r.first,L"已关闭",nullptr,slot,r.second,nullptr});
    }
    std::sort(next.begin(),next.end(),[](const Row& a,const Row& b){
        if(bool(a.h)!=bool(b.h))return a.h!=nullptr;
        int cmp=_wcsicmp(a.app.c_str(),b.app.c_str());
        return cmp?cmp<0:a.slot<b.slot;
    });
    bool same=next.size()==rows.size(),titleChanged=false;
    for(size_t i=0;same&&i<next.size();++i){
        if(next[i].key!=rows[i].key || next[i].h!=rows[i].h || next[i].rank!=rows[i].rank)same=false;
        else if(rows[i].title!=next[i].title){rows[i].title=std::move(next[i].title);titleChanged=true;}
    }
    static bool lastEnabled=true;
    if(same&&!titleChanged&&lastEnabled==enabled)return;
    lastEnabled=enabled;
    if(!same){
        for(auto& r:next)for(auto& old:rows)if(r.key==old.key&&old.h==r.h){
            r.icon=old.icon;r.iconTried=old.iconTried;old.icon=nullptr;break;
        }
        if(focusRow>=0){
            auto key=rows[focusRow].key;focusRow=-1;
            for(size_t i=0;i<next.size();++i)if(next[i].key==key){focusRow=int(i);break;}
        }
        freeRows();rows.swap(next);
        scrollPos=std::min(scrollPos,std::max(0,int(rows.size())-page));
        if(focusRow>=int(rows.size()))focusRow=-1;
        down=-1;
    }
    InvalidateRect(panel,nullptr,FALSE);
}
static void fill(HDC dc,RECT r,COLORREF color,int radius=0){
    SetDCBrushColor(dc,color);
    if(radius)RoundRect(dc,r.left,r.top,r.right+1,r.bottom+1,px(radius*2),px(radius*2));
    else FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
}
static void text(HDC dc,const wstring& s,RECT r,int font,COLORREF c,bool center=false){
    SelectObject(dc,fonts[font]);SetTextColor(dc,c);
    DrawTextW(dc,s.c_str(),-1,&r,DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS|(center?DT_CENTER:DT_LEFT));
}
static void drawIcon(HDC dc,Row& r,int y){
    if(!r.iconTried&&r.h&&!testing){
        auto it=windows.find(r.h);
        if(it!=windows.end()){
            r.iconTried=true;
            const auto& e=*it;
            DWORD_PTR result=0;
            SendMessageTimeoutW(e.first,WM_GETICON,ICON_SMALL2,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,20,&result);
            if(!result)result=GetClassLongPtrW(e.first,GCLP_HICONSM);
            if(!result)result=GetClassLongPtrW(e.first,GCLP_HICON);
            if(result)r.icon=CopyIcon((HICON)result);
            if(!r.icon&&!e.second.path.empty())ExtractIconExW(e.second.path.c_str(),0,nullptr,&r.icon,1);
        }
    }
    if(r.icon)DrawIconEx(dc,px(24),px(y+14),r.icon,px(20),px(20),0,nullptr,DI_NORMAL);
    else{
        fill(dc,box(22,y+12,24,24),pale,6);
        text(dc,r.app.substr(0,1),box(22,y+12,24,24),1,muted,true);
    }
}
static wstring number(int n){wchar_t b[20];swprintf(b,20,L"%d",n);return b;}
static int at(int x,int y){
    POINT p={x,y};RECT r;
    for(int i=0;i<page && i+scrollPos<int(rows.size());++i)for(int n=1;n<=5;++n){
        r=box(242+(n-1)*59,firstY+i*rowH+5,56,38);
        if(PtInRect(&r,p))return (i+scrollPos+1)*10+n;
    }
    return -1;
}
static void click(int id){
    if(config.empty())return;
    if(id>=11 && id/10<=int(rows.size())){
        focusRow=id/10-1;setLevel(rows[focusRow].key,id%10);
    }
}
static void paint(HDC dc){
    if(!fonts[0]){
        int sizes[]={13,14,15};
        for(int i=0;i<3;++i)fonts[i]=CreateFontW(-px(sizes[i]),0,0,0,i==2?600:400,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    }
    int saved=SaveDC(dc);
    SetBkMode(dc,TRANSPARENT);SelectObject(dc,GetStockObject(DC_BRUSH));SelectObject(dc,GetStockObject(NULL_PEN));
    fill(dc,box(0,0,width,height),paper);
    fill(dc,box(0,0,width,firstY),pale);
    text(dc,L"程序 / 窗口标题",box(24,0,188,firstY),0,muted);
    for(int n=1;n<=5;++n)text(dc,labels[n],box(242+(n-1)*59,0,56,firstY),0,muted,true);
    if(rows.empty())text(dc,L"暂无可管理的窗口",box(0,firstY,width,height-firstY),1,muted,true);
    for(int i=0;i<page&&i+scrollPos<int(rows.size());++i){
        int idx=i+scrollPos,y=firstY+i*rowH;
        Row& r=rows[idx];
        if(idx==focusRow)fill(dc,box(0,y,width,rowH),RGB(246,250,250));
        drawIcon(dc,r,y);
        text(dc,r.app,box(56,y+2,134,23),1,r.h?ink:muted);
        text(dc,L"#"+number(r.slot),box(190,y+2,43,23),0,muted,true);
        text(dc,r.title,box(56,y+23,177,21),0,muted);
        for(int n=1;n<=5;++n){
            int x=242+(n-1)*59,id=(idx+1)*10+n;bool selected=r.rank==n;
            if(selected||hover==id)fill(dc,box(x+7,y+9,42,30),selected?(enabled?teal:muted):mint,7);
            text(dc,number(n),box(x,y,56,rowH),2,selected?paper:(hover==id?teal:muted),true);
        }
        fill(dc,box(22,y+rowH-1,510,1),line);
    }
    if(rows.size()>page){
        int track=page*rowH-12,thumb=std::max(22,track*page/int(rows.size()));
        fill(dc,box(width-9,firstY+6+(track-thumb)*scrollPos/(int(rows.size())-page),4,thumb),RGB(184,197,205),2);
    }
    RestoreDC(dc,saved);
}
static void redraw(){
    if(panel)InvalidateRect(panel,nullptr,FALSE);
}
static LRESULT CALLBACK panelProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_ERASEBKGND:return TRUE;
    case WM_PRINTCLIENT:paint((HDC)wp);return 0;
    case WM_PAINT:{
        PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);
        HDC mem=CreateCompatibleDC(dc);HBITMAP bm=CreateCompatibleBitmap(dc,px(width),px(height));
        auto old=SelectObject(mem,bm);paint(mem);BitBlt(dc,0,0,px(width),px(height),mem,0,0,SRCCOPY);
        SelectObject(mem,old);DeleteObject(bm);DeleteDC(mem);EndPaint(h,&ps);return 0;}
    case WM_DPICHANGED:{
        dpi=HIWORD(wp);resetFonts();RECT* r=(RECT*)lp;
        SetWindowPos(h,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);redraw();return 0;}
    case WM_MOUSEMOVE:{
        if(dragOffset>=0 && rows.size()>page){
            int track=px(page*rowH-12),thumb=px(std::max(22,(page*rowH-12)*page/int(rows.size())));
            int range=int(rows.size())-page;
            int y=GET_Y_LPARAM(lp)-px(firstY+6)-dragOffset;
            scrollPos=std::max(0,std::min(range,MulDiv(y,range,track-thumb)));redraw();return 0;
        }
        int id=at(GET_X_LPARAM(lp),GET_Y_LPARAM(lp));
        if(id!=hover){hover=id;redraw();TRACKMOUSEEVENT t={sizeof(t),TME_LEAVE,h,0};TrackMouseEvent(&t);}
        SetCursor(LoadCursor(nullptr,id>0?IDC_HAND:IDC_ARROW));return 0;}
    case WM_MOUSELEAVE:hover=-1;redraw();return 0;
    case WM_LBUTTONDOWN:{
        SetCapture(h);
        int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp);
        if(rows.size()>page && x>=px(width-18) && y>=px(firstY) && y<px(height)){
            int track=page*rowH-12,thumb=std::max(22,track*page/int(rows.size()));
            int offset=y-px(firstY+6+(track-thumb)*scrollPos/(int(rows.size())-page));
            if(offset>=0 && offset<px(thumb))dragOffset=offset;
            else {scrollPos=std::max(0,std::min(int(rows.size())-page,scrollPos+(offset<0?-page:page)));redraw();}
        }else down=at(x,y);
        return 0;}
    case WM_LBUTTONUP:{
        int id=down;down=-1;ReleaseCapture();
        if(id>0&&id==at(GET_X_LPARAM(lp),GET_Y_LPARAM(lp)))click(id);
        return 0;}
    case WM_CAPTURECHANGED:dragOffset=down=-1;return 0;
    case WM_MOUSEWHEEL:
        scrollPos=std::max(0,std::min(int(rows.size())-page,scrollPos-GET_WHEEL_DELTA_WPARAM(wp)/120*2));
        hover=-1;redraw();return 0;
    case WM_KEYDOWN:
        if(wp==VK_ESCAPE){DestroyWindow(h);return 0;}
        if(rows.empty())break;
        if(wp==VK_DOWN||wp==VK_UP){
            focusRow=std::max(0,std::min(int(rows.size())-1,focusRow+(wp==VK_DOWN?1:-1)));
            scrollPos=std::max(focusRow-page+1,std::min(scrollPos,focusRow));redraw();return 0;
        }
        if(wp>='1'&&wp<='5'&&focusRow>=0)click((focusRow+1)*10+int(wp-'0'));
        break;
    case WM_DESTROY:panel=nullptr;freeRows();resetFonts();hover=down=focusRow=-1;scrollPos=0;return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
static void openPanel(){
    if(!panel){
        HDC dc=GetDC(nullptr);dpi=GetDeviceCaps(dc,LOGPIXELSX);ReleaseDC(nullptr,dc);
        DWORD style=WS_CAPTION|WS_SYSMENU;
        RECT r=box(0,0,width,height),work;
        AdjustWindowRectEx(&r,style,FALSE,WS_EX_TOPMOST);
        SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
        int w=r.right-r.left,h=r.bottom-r.top;
        panel=CreateWindowExW(WS_EX_TOPMOST,L"LayersNativePanel",L"WindowRank",style,
            (work.left+work.right-w)/2,std::max(int(work.top),int(work.top+work.bottom-h)/2),w,h,nullptr,nullptr,instance,nullptr);
        refreshPanel();
    }
    ShowWindow(panel,SW_SHOWNORMAL);
    if(!IsWindowVisible(panel))ShowWindow(panel,SW_SHOW);
    SetForegroundWindow(panel);
}
