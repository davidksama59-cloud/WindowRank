
static bool rootShown,levelsShown;
static int checkStep;
static void CALLBACK inspectFrame(HWND,UINT,UINT_PTR timer,DWORD){
    if(!trackingFrame){KillTimer(nullptr,timer);return;}
    RECT r;
    if(checkStep==0){
        int pos=position(checkRoot,checkSub);
        rootShown=pos>=0 && GetMenuItemRect(nullptr,checkRoot,pos,&r);
        PostMessageW(owner,WM_KEYDOWN,VK_UP,1);
    }else if(checkStep==1)PostMessageW(owner,WM_KEYDOWN,VK_RIGHT,1);
    else if(checkStep==2){
        if(GetMenuItemRect(nullptr,checkSub,0,&r))PostMessageW(owner,WM_KEYDOWN,VK_HOME,1);
    }
    else if(checkStep==3){
        levelsShown=GetMenuItemRect(nullptr,checkSub,0,&r)&&GetMenuItemRect(nullptr,checkSub,4,&r);
        if(levelsShown && GetMenuItemRect(nullptr,checkSub,0,&r)){
            POINT pt={(r.left+r.right)/2,(r.top+r.bottom)/2};
            observeFrame(WM_LBUTTONDOWN,pt);
            menuRelease(pt);
        }
        EndMenu();
    }
    if(checkStep>=6){KillTimer(nullptr,timer);EndMenu();}
    ++checkStep;
}
static int checkFrames(){
    EnumWindows(discover,0);
    FILE* out=_wfopen(L"frame-check.txt",L"wb");
    if(!out)return 101;
    int result=0,checked=0;
    for(auto& e:windows){
        HWND h=e.first;if(!active(e.second))continue;
        RECT r;GetWindowRect(h,&r);POINT pt={};
        HWND strip=titleStrip(h);RECT bar;
        if(strip&&GetWindowRect(strip,&bar)){
            pt.x=bar.left+25;pt.y=(bar.top+bar.bottom)/2;
            POINT address={pt.x,bar.bottom+45};
            if(frameHit(h,address)){result=105;fprintf(out,"address hit!\n");continue;}
        }else{
            for(int y:{24,15,34,40}){
                for(int x:{5,6,7,4,3,2,8,1}){
                    POINT p={r.left+(r.right-r.left)*x/10,r.top+y};
                    if(frameHit(h,p)){pt=p;break;}
                }
                if(pt.x||pt.y)break;
            }
        }
        if(!frameHit(h,pt)){fprintf(out,"id=%lu no-drag-zone\n",(unsigned long)(UINT_PTR)h);continue;}
        HMENU m=GetSystemMenu(h,FALSE);int before=GetMenuItemCount(m);
        if(before>0)attach(e.second,m);
        rootShown=levelsShown=false;checkStep=checkedLevel=0;
        UINT_PTR timer=SetTimer(nullptr,0,115,inspectFrame);
        displayFrame(h,pt);KillTimer(nullptr,timer);
        auto it=extensions.find(h);
        if(it!=extensions.end()){detach(it->second);extensions.erase(it);}
        bool restored=GetMenuItemCount(m)==before;
        fprintf(out,"id=%lu strip=%d before=%d root=%d levels=%d restored=%d choice=%d\n",
            (unsigned long)(UINT_PTR)h,strip!=nullptr,before,rootShown,levelsShown,restored,checkedLevel);
        if(!restored||!rootShown||!levelsShown||checkedLevel!=5)result=104;
        ++checked;waitForEvents(100);
    }
    fclose(out);return checked?result:102;
}
