// The window: events, pointer, keyboard, text fields, scrolling and dialogs.
// Application state, layout, commands and persistence live in the Blood package.
#include "van.h"
#include <commdlg.h>
#include <dwmapi.h>
#include <richedit.h>
#include <ole2.h>
#include <shellapi.h>
#include <stdio.h>
#include <math.h>
#include <imm.h>
#define BAR 56                     // the top bar, which takes the place of a title bar

typedef struct { RECT area; int id,tip; } Hit;
typedef struct { int id; float level; } Fade;

HWND root,field[FIELDS];
RECT placed[FIELDS];
Pane pane[PANES];
int hidden,setting,testing;
int guest;                         // a test beside a VẦN that people use
double step,manualUntil;
static int shifted[FIELDS];        // these only move, as soon as the frame is painted
static HBRUSH paper,ink;
static Hit hit[2048],claim[8];
static Fade fades[24];
static int nhit,nclaim,nfade;
static int hover,down,edge,xclick,yclick,startX,pointerX=-1,pointerY,moved,grab,flips;
static int resting=-1;             // packed pointer position, -1 when outside
static HWND lastField;            // where the keyboard goes when the window gets it back
static wchar_t selected[32768];
static wchar_t tips[16384];        // what the buttons of this frame say when the pointer rests on them
static int tipsUsed;
static double hintAt;
static int mode;                   // 1: another view covers the text fields and takes the keys, 2: a code is asked for
static int version;
static int closing;        // 1 when the window was told to close, 2 while the songs are being saved
static int screenDpi=96,zoom=100;
static int altShown,keysDone;

double now_ms(void){
    static LARGE_INTEGER rate;
    LARGE_INTEGER t;
    if(!rate.QuadPart)QueryPerformanceFrequency(&rate);
    QueryPerformanceCounter(&t);
    return t.QuadPart*1000.0/rate.QuadPart;
}

// ---- Events ----------------------------------------------------------------
// Window messages run on their own fiber. While a border is being dragged,
// Windows keeps that fiber inside a loop of its own, and the app can still be
// resumed from there to lay out and draw the window at its new size.
static void *app,*pump;
static int queue[32],queued,handed,redraw,moving,playing,serving;
// When the key or button behind an event went down, however late the app gets to it.
static double queuedAt[32],inputAt,pressedAt,handedAt;
static double due=-1,frameAt,frameDone;

void post(int id){
    if(id==FRAME){redraw=1;return;}
    for(int i=0;i<queued;i++)
        if((queue[i]==id&&(id<=FILTERED||id==KEPT||id==NEWER))||(id==CARET&&queue[i]==WROTE))return;
    if(queued<32){queuedAt[queued]=inputAt;queue[queued++]=id;}
}
static int pop(void){
    int id=queue[0];
    handedAt=queuedAt[0];
    memmove(queue,queue+1,--queued*sizeof(*queue));memmove(queuedAt,queuedAt+1,queued*sizeof(*queuedAt));
    return id;
}
static void hand(int id){handed=id;SwitchToFiber(app);}
void animate(void){moving=1;}
void beat_ready(void){PostMessageW(root,WM_APP,0,0);}
static int frame_wanted(void){
    return (redraw||moving||playing)&&IsWindowVisible(root)&&!IsIconic(root);
}
static void serve(void){
    if(serving||GetCurrentFiber()!=pump)return;
    serving=1;
    while(queued)hand(pop());
    if(frame_wanted())hand(3);
    else if(due>=0&&now_ms()>=due){due=-1;hand(4);}
    serving=0;
}
// Start each frame just after the screen refreshes. An idle window draws nothing.
static void pace(void){
    static int early;
    double start=now_ms();
    if(start-frameDone>=4)return;    // after a rest, answer at once
    HRESULT ok=DwmFlush();
    // Without a compositor to wait for, fall back to an ordinary pause.
    early=FAILED(ok)||now_ms()-start<.2?early+1:0;
    if(early>4)Sleep(8);
}
// RichEdit has keys of its own for alignment, spacing, capitals and accents.
// They would restyle the lyrics, so only the plain editing keys get through.
static int restyles(int key){
    if(GetKeyState(VK_MENU)&0x8000)return 0;    // AltGr types a character
    if(key=='A')return (GetKeyState(VK_SHIFT)&0x8000)!=0;
    return (key>='0'&&key<='9')||(key>='B'&&key<='Z'&&!strchr("CVXYZ",key))||(key>=VK_OEM_1&&key<=VK_OEM_102);
}
// The keyboard belongs to a text field, or to the beat after a click on the player. Then Space
// plays and pauses, and the first letter goes back into the lyrics.
static void give(int i){
    lastField=field[i];
    if(!hidden)SetFocus(field[i]);
}
int holder(void){
    HWND now=hidden?lastField:GetFocus();
    for(int i=0;i<FIELDS;i++)if(now&&field[i]==now)return i;
    return -1;
}
int hovered(void){return hover;}
void clicked(int x,int y){xclick=dp(x);yclick=dp(y);}     // where a menu opens
static int held(int key){return (GetKeyState(key)&0x8000)!=0;}
static void show_alt(void){int now=held(VK_MENU)&&!held(VK_CONTROL);if(now!=altShown){altShown=now;post(FRAME);}}
static int shortcut(MSG *m){
    int key=(int)m->wParam,id=0;
    if(m->message==WM_SYSKEYDOWN||m->message==WM_SYSKEYUP||m->message==WM_KEYUP)show_alt();
    if(m->message==WM_KEYUP||m->message==WM_SYSKEYUP)keysDone++;     // qa.py waits for it
    if(m->message==WM_SYSKEYDOWN&&!mode){
        id=key==VK_UP?LINE_UP:key==VK_DOWN?LINE_DOWN:key>='1'&&key<='9'?PICK_1+key-'1':0;
        if(id&&(id>=PICK_1||m->hwnd==field[LYRICS])){post(id);return 1;}
        return 0;
    }
    if(m->message!=WM_KEYDOWN)return 0;
    if(mode==2){
        id=(key=='V'&&held(VK_CONTROL))||(key==VK_INSERT&&held(VK_SHIFT))?PASTE:key==VK_ESCAPE?BACK:key==VK_RETURN?TAP:key==VK_BACK?UNTAP
            :key==VK_LEFT?KEY_LEFT:key==VK_RIGHT?KEY_RIGHT:key==VK_HOME?KEY_HOME:key==VK_END?KEY_END:key==VK_DELETE?KEY_DELETE:0;
        if(id)post(id);
        return id!=0;
    }
    HWND w=m->hwnd;
    int ctrl=held(VK_CONTROL),shift=held(VK_SHIFT),repeat=(m->lParam&1<<30)!=0,beat=w==root&&lastField==root;
    if(hintAt>0){hint_hide();hintAt=0;}
    if(key==VK_ESCAPE)id=BACK;
    else if(key==VK_TAB&&!ctrl)id=shift?REPLAY:PLAY;
    else if(key==VK_F1)id=HELP_VIEW;
    else if(key==VK_F5||key==VK_F11)id=STAGE_VIEW;
    else if(mode&&!ctrl)id=key==VK_SPACE?PLAY:key==VK_RETURN?TAP:key==VK_BACK?UNTAP:key==VK_LEFT?KEY_LEFT:key==VK_RIGHT?KEY_RIGHT
        :key==VK_UP?KEY_UP:key==VK_DOWN?KEY_DOWN:key==VK_HOME?KEY_HOME:key==VK_OEM_PLUS||key==VK_ADD?BIGGER:key==VK_OEM_MINUS||key==VK_SUBTRACT?SMALLER:-1;
    else if(ctrl){
        if(held(VK_MENU))return 0;      // AltGr types a character
        if(key=='A'&&w!=field[LYRICS]&&!mode){SendMessageW(w,EM_SETSEL,0,-1);return 1;}
        if(key=='V'&&w==field[LYRICS]){if(!repeat)paste_clean(w);return 1;}
        id=key=='N'?NEW_SONG:key=='O'?OPEN_BEAT:key=='S'?SAVE:key=='B'?SIDEBAR:key=='L'?LOOP:key=='F'?FIND:key=='M'||key=='E'?SECTION_MENU
            :key=='T'?STAMP:key=='D'?DOUBLE_LINE:key=='R'?RECORD:key=='P'?STAGE_VIEW:key=='C'&&shift?COPY_ALL:key==VK_RETURN||key==VK_SPACE?PLAY
            :key>='1'&&key<='5'?TAB_1+key-'1':key==VK_OEM_PLUS||key==VK_ADD?BIGGER:key==VK_OEM_MINUS||key==VK_SUBTRACT?SMALLER:key=='0'||key==VK_NUMPAD0?NORMAL_SIZE:0;
        if(!id&&w==field[LYRICS]&&restyles(key))return 1;
    }else if(key==VK_SPACE&&beat)id=PLAY;
    else if(key==VK_RETURN&&(w==field[SEARCH]||w==field[FILTER]))id=FOUND;
    else if((key==VK_RETURN||key==VK_DOWN)&&w==field[TITLE]){give(LYRICS);return 1;}
    else if(key==VK_INSERT&&shift&&w==field[LYRICS]){paste_clean(w);return 1;}
    if(id==-1)return 1;
    // Holding a key must not stop and start the beat, or make a row of new songs.
    if(id&&repeat&&id!=KEY_LEFT&&id!=KEY_RIGHT&&id!=KEY_UP&&id!=KEY_DOWN&&id!=BIGGER&&id!=SMALLER)return 1;
    if(id){post(id);return 1;}
    if(beat&&!mode&&!ctrl){give(LYRICS);m->hwnd=field[LYRICS];}
    return 0;
}
static void CALLBACK run(void *unused){
    (void)unused;
    int paced=0;
    for(;;){
        MSG m;
        // Take all waiting input first, so a frame always shows the latest state.
        while(!queued&&PeekMessageW(&m,NULL,0,0,PM_REMOVE)){
            int age=(int)(GetTickCount()-m.time);
            inputAt=now_ms()-(age>16&&age<5000?age:0);
            if(m.message==WM_QUIT)post(1);
            else if(!menu_message(&m)&&!shortcut(&m)){TranslateMessage(&m);DispatchMessageW(&m);}
        }
        double left=due<0?1e9:due-now_ms();
        if(queued)hand(pop());
        else if(frame_wanted()){
            if(!paced){pace();paced=1;continue;}
            hand(3);
        }else if(left<=0){due=-1;hand(4);}
        else MsgWaitForMultipleObjectsEx(0,NULL,left>1e8?INFINITE:(DWORD)ceil(left),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        paced=0;
    }
}
// rest: 0 while something plays, otherwise the milliseconds until the app wants
// a TICK. Negative means that it only wants to hear about input.
int win_event(int rest){
    if((rest==0)!=playing)SetThreadExecutionState(ES_CONTINUOUS|(rest==0?ES_DISPLAY_REQUIRED|ES_SYSTEM_REQUIRED:0));
    playing=rest==0;
    // A window that cannot be seen gets a slow tick instead of frames.
    due=rest<0?-1:now_ms()+(rest?rest:50);
    if(closing==2)closing=0;   // still here: somebody chose to stay
    SwitchToFiber(pump);
    if(handed==CLOSED)closing=2;
    return handed;
}

// Ease a value towards its goal, independent of the frame rate.
double toward(double at,double goal){
    at+=(goal-at)*(1-exp(-step/55));
    return fabs(goal-at)<.5?goal:at;
}

// ---- Pointer ---------------------------------------------------------------
static int target(int x,int y){
    POINT pt={x,y};
    for(int i=nhit-1;i>=0;--i)if(PtInRect(&hit[i].area,pt))return hit[i].id;
    return 0;
}
static float level(int id){
    for(int i=0;i<nfade;i++)if(fades[i].id==id)return fades[i].level;
    return 0;
}
static void step_fades(void){
    int lit=down&&down!=hover?0:hover,known=0;
    for(int i=0;i<nfade;i++){
        Fade *f=&fades[i];
        int want=f->id==lit;
        f->level+=(float)(want?step/70:-step/150);
        if(want)known=1;
        if(f->level<=0&&!want){*f=fades[--nfade];i--;continue;}
        if(f->level>1)f->level=1;
        if(f->level!=want)animate();
    }
    if(lit&&!known&&nfade<24){fades[nfade++]=(Fade){lit,(float)min(1,step/70)};animate();}
}
// Numbers that glide towards their goal, such as the width of the sidebar.
static struct { double at; int goal,known; } eased[48];
int win_ease(int i,int goal){
    if(!eased[i].known){eased[i].known=1;eased[i].at=goal;}
    eased[i].goal=goal;
    if(eased[i].at!=goal)animate();
    return (int)lround(eased[i].at);
}
int win_mix(int from,int to,int amount){return blend(from,to,amount);}
int win_glow(int id,int rest,int hot){
    int color=blend(rest,hot,(int)(255*level(id)));
    return id&&down==id&&hover==id?blend(color,0,34):color;
}

void add_hit(RECT area,int id){if(nhit<2048)hit[nhit++]=(Hit){area,id,-1};}
// What the last button says when the pointer rests on it: "text" or "text<tab>keys".
void win_tip(Bytes p,size_t n){
    if(!nhit)return;
    int room=(int)(sizeof(tips)/sizeof(*tips))-tipsUsed-1;
    int len=n&&room>1?MultiByteToWideChar(CP_UTF8,0,(const char*)p,(int)n,tips+tipsUsed,room):0;
    if(len<=0)return;
    hit[nhit-1].tip=tipsUsed;tips[tipsUsed+len]=0;tipsUsed+=len+1;
}
void add_tip(const wchar_t *s){
    int room=(int)(sizeof(tips)/sizeof(*tips))-tipsUsed,len=(int)wcslen(s)+1;
    if(!nhit||len>room)return;
    wmemcpy(tips+tipsUsed,s,len);hit[nhit-1].tip=tipsUsed;tipsUsed+=len;
}
static void hide_hint(void){if(hintAt>0){hint_hide();hintAt=0;}KillTimer(root,2);}
static void aim(int id){
    if(id==hover)return;
    // Going from one button to the next shows the next explanation sooner.
    int quick=hintAt>0;
    hide_hint();hover=id;
    if(id&&!hidden&&!down)SetTimer(root,2,quick?120:480,NULL);
}
static void explain(void){
    KillTimer(root,2);
    if(hidden||down||menu_shown()||GetForegroundWindow()!=root)return;
    for(int i=nhit-1;i>=0;i--)if(hit[i].id==hover&&hover){
        if(hit[i].tip<0)return;
        RECT r=hit[i].area;MapWindowPoints(root,NULL,(POINT*)&r,2);
        hint_show(root,r,tips+hit[i].tip);hintAt=now_ms();return;
    }
}

// ---- Scrolling -------------------------------------------------------------
static int height_of(Pane *p){return p->view.bottom-p->view.top;}
double limit_of(Pane *p){return max(0,p->content-height_of(p));}
static int thumb_size(Pane *p){
    int view=height_of(p);
    return min(view,max(px(30),MulDiv(view,view,max(1,p->content))));
}
void draw_thumb(int i){
    Pane *p=&pane[i];
    double limit=limit_of(p);
    if(limit<2||height_of(p)<px(40))return;
    float glow=down==THUMBS+i?1:level(THUMBS+i),wide=(3+3*glow)*dpi/96.f;
    float at=(float)((height_of(p)-thumb_size(p))*min(limit,p->at)/limit);
    frame_shape(p->view.right-px(3)-wide,p->view.top+at,wide,(float)thumb_size(p),wide/2,
        blend(0x343743,0x747a8a,(int)(255*glow)));
    add_hit((RECT){p->view.right-px(12),p->view.top,p->view.right,p->view.bottom},THUMBS+i);
}
static void drag_thumb(int i,int y){
    Pane *p=&pane[i];
    int room=height_of(p)-thumb_size(p);
    if(room>0)p->goal=max(0,min(limit_of(p),(y-grab-p->view.top)*limit_of(p)/room));
    post(FRAME);
}
// Draw a scrolling view. Rows keep their natural position: C moves and clips them.
// Returns how far the content has scrolled, so the app can skip hidden rows.
int win_pane(int i,int x,int y,int w,int h,int content){
    Pane *p=&pane[i];
    p->view=(RECT){px(x),px(y),px(x+w),px(y+h)};
    p->content=px(content);
    p->goal=max(0,min(limit_of(p),p->goal));
    p->at=min(limit_of(p),p->at);
    if(p->at!=p->goal){p->at=toward(p->at,p->goal);animate();}
    int off=(int)lround(p->at);
    frame_view(&p->view,-off);
    return dp(off);
}
// Rows dissolve towards an edge that hides more of them.
void win_pane_end(int i,int color){
    RECT v=pane[i].view;
    int most=min(px(18),(v.bottom-v.top)/4);
    int above=min(most,(int)pane[i].at),below=min(most,(int)(limit_of(&pane[i])-pane[i].at));
    frame_view(NULL,0);
    if(above>0)frame_shade((RECT){v.left,v.top,v.right-px(10),v.top+above},color,1);
    if(below>0)frame_shade((RECT){v.left,v.bottom-below,v.right-px(10),v.bottom},color,0);
    draw_thumb(i);
}
void win_rewind(int i){pane[i].at=pane[i].goal=0;}
void win_reveal(int i,int y,int h){
    Pane *p=&pane[i];
    if(px(y)<p->goal)p->goal=px(y);
    else if(px(y+h)>p->goal+height_of(p))p->goal=px(y+h)-height_of(p);
}
// Glide until y stands at the top of the view, or as near as the content allows.
void win_aim_pane(int i,int y){
    if(now_ms()<manualUntil)return;
    double goal=max(0,min(limit_of(&pane[i]),px(y)));
    if(goal!=pane[i].goal){pane[i].goal=goal;animate();}
}
static void wheel(POINT pt,int delta){
    UINT lines=3;
    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
    for(int i=0;i<PANES;i++)if(PtInRect(&pane[i].view,pt)){
        Pane *p=&pane[i];
        double notch=lines>50?height_of(p)*.9:lines*(double)px(35);
        p->goal=max(0,min(limit_of(p),p->goal-delta*notch/WHEEL_DELTA));
        post(FRAME);return;
    }
}

// ---- Text fields -----------------------------------------------------------
// An empty field says what it is for. The words arrive together with the background, so they never flicker.
static WNDPROC boxProc;
static void paint_empty(HWND w,HDC out){
    int i=0;while(i<FIELDS-1&&field[i]!=w)i++;
    const wchar_t *say=i==TITLE?L"Đặt tên bài…":i==SEARCH?L"Tìm vần cho từ bất kỳ…":i==FILTER?L"Tìm bài…":L"Ghi nhanh ý tưởng, câu chưa dùng, vần để dành…";
    RECT r;GetClientRect(w,&r);
    int wide=r.right,tall=r.bottom;
    HDC dc=CreateCompatibleDC(out);
    HBITMAP map=CreateCompatibleBitmap(out,max(1,wide),max(1,tall));
    HGDIOBJ oldMap=SelectObject(dc,map),oldFont=SelectObject(dc,(HFONT)SendMessageW(w,WM_GETFONT,0,0));
    FillRect(dc,&r,i==NOTES?paper:ink);
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,rgb(0x6d7180));
    r.left+=i==TITLE?0:px(1);
    DrawTextW(dc,say,-1,&r,DT_NOPREFIX|(i==NOTES?DT_WORDBREAK:DT_SINGLELINE));
    BitBlt(out,0,0,wide,tall,dc,0,0,SRCCOPY);
    SelectObject(dc,oldFont);SelectObject(dc,oldMap);DeleteObject(map);DeleteDC(dc);
}
static LRESULT CALLBACK box(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    if((msg==WM_PAINT||msg==WM_PRINTCLIENT||msg==WM_ERASEBKGND)&&!GetWindowTextLengthW(w)){
        if(msg==WM_PRINTCLIENT)paint_empty(w,(HDC)wp);
        else if(msg==WM_PAINT){PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);paint_empty(w,dc);EndPaint(w,&ps);}
        return msg==WM_ERASEBKGND;
    }
    LRESULT out=CallWindowProcW(boxProc,w,msg,wp,lp);
    if(msg==WM_MOUSEWHEEL&&w!=field[NOTES])return SendMessageW(root,msg,wp,lp);
    return out;
}
static void dress(int i){
    if(i==LYRICS)page_dress();
    else if(i!=BEAT){
        SendMessageW(field[i],WM_SETFONT,(WPARAM)font(i==TITLE?19:i==FILTER?14:15,i==TITLE?SEMIBOLD:REGULAR),TRUE);
        if(i==TITLE)SendMessageW(field[i],EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
    }
}
static void rescale(void){
    dpi=max(48,MulDiv(screenDpi,zoom,100));
    forget_fonts();frame_repaint();
    for(int i=0;i<FIELDS;i++){dress(i);placed[i]=(RECT){0};}
    post(FRAME);
}
int win_zoom(int percent){
    if(percent>=80&&percent<=200&&percent!=zoom){zoom=percent;rescale();}
    return zoom;
}

// ---- Window ----------------------------------------------------------------
static int frame_size(void){return GetSystemMetricsForDpi(SM_CYSIZEFRAME,screenDpi)+GetSystemMetricsForDpi(SM_CXPADDEDBORDER,screenDpi);}
static void claim_at(int x,int y){
    POINT pt={x,y};
    int id=target(x,y);
    if(id>=THUMBS&&id<THUMBS+PANES)return;
    for(int i=nclaim-1;i>=0;i--)if(PtInRect(&claim[i].area,pt)){give(claim[i].id);post(FRAME);return;}
}
int win_metric(int key);
int win_update(int what,Bytes p,size_t n);
static int drags(int id){return id==WAVE||id==HANDLE_A||id==HANDLE_B||id==VOLUME||(id>=FLAGS&&id<LINES);}
static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp);
    switch(msg){
    case WM_APP:post(DECODED);return 0;
    // For qa.py: where a button is, how far the beat is, and which field has the keyboard.
    case WM_APP+1:for(int i=nhit-1;testing&&i>=0;i--)if(hit[i].id==(int)wp)return PACK(hit[i].area);return testing?page_spot((int)wp):0;
    case WM_APP+5:post(SETTLED);return 0;
    case WM_APP+6:post(KEPT);return 0;
    case WM_APP+7:post(NEWER);return 0;
    case WM_ENDSESSION:if(wp)win_kept(-1,4000);return 0;      // Windows shuts down
    case WM_APP+3:return closing?0:version;      // another copy wants to know. One that closes makes room for any
    case WM_APP+4:if(testing)*(volatile int*)(intptr_t)wp=0;return 0;     // qa.py wants a crash
    case WM_APP+2:return !testing?0:wp==0?(playing?sound_position():-1):wp==1?holder():win_metric((int)wp);
    // The app draws its own title bar. Windows keeps the borders for resizing and the shadow.
    case WM_NCCALCSIZE:if(wp){
        RECT *r=&((NCCALCSIZE_PARAMS*)lp)->rgrc[0];LONG top=r->top;
        LRESULT out=DefWindowProcW(w,msg,wp,lp);
        if(out)return out;
        r->top=top+(IsZoomed(w)?frame_size():0);
        return 0;
    }break;
    case WM_NCHITTEST:{
        LRESULT at=DefWindowProcW(w,msg,wp,lp);
        if(at!=HTCLIENT)return at;
        POINT pt={x,y};ScreenToClient(w,&pt);
        RECT r;GetClientRect(w,&r);
        int size=frame_size();
        if(!IsZoomed(w)&&pt.y<size*3/4)return pt.x<size*2?HTTOPLEFT:pt.x>=r.right-size*2?HTTOPRIGHT:HTTOP;
        return pt.y<px(BAR)&&!target(pt.x,pt.y)?HTCAPTION:HTCLIENT;
    }
    case WM_NCMOUSEMOVE:aim(0);resting=-1;post(FRAME);break;
    case WM_SYSCOMMAND:if((wp&0xfff0)==SC_KEYMENU&&lp!=' ')return 0;break;     // Alt alone shows numbers, not a menu
    case WM_ACTIVATE:if(LOWORD(wp)==WA_INACTIVE){menu_close();hide_hint();}show_alt();post(FRAME);break;
    case WM_MOVE:menu_close();toast_hide();return 0;
    case WM_GETMINMAXINFO:((MINMAXINFO*)lp)->ptMinTrackSize=(POINT){px(900),px(600)};return 0;
    case WM_DPICHANGED:{
        screenDpi=LOWORD(wp);
        RECT *r=(RECT*)lp;SetWindowPos(w,NULL,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER);
        rescale();return 0;
    }
    case WM_SIZE:menu_close();toast_hide();post(FRAME);serve();return 0;
    case WM_ENTERSIZEMOVE:case WM_ENTERMENULOOP:SetTimer(w,1,USER_TIMER_MINIMUM,NULL);return 0;
    case WM_EXITSIZEMOVE:case WM_EXITMENULOOP:KillTimer(w,1);post(FRAME);return 0;
    case WM_TIMER:if(wp==2)explain();else serve();return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PRINTCLIENT:frame_show((HDC)wp);return 0;
    case WM_PAINT:{
        PAINTSTRUCT ps;HDC out=BeginPaint(w,&ps);
        frame_show(out);
        EndPaint(w,&ps);return 0;
    }
    case WM_CTLCOLOREDIT:{
        int notes=(HWND)lp==field[NOTES];
        SetTextColor((HDC)wp,rgb(0xf0f1f5));SetBkColor((HDC)wp,rgb(notes?PAPER:INK));
        return (LRESULT)(notes?paper:ink);
    }
    case WM_SETCURSOR:
        // WM_MOUSEMOVE follows and picks the pointer for what lies under it.
        if((HWND)wp==w&&LOWORD(lp)==HTCLIENT)return TRUE;
        break;
    case WM_MOUSEMOVE:{
        pointerX=dp(x);pointerY=dp(y);resting=(int)lp;flips=0;
        int captured=GetCapture()==w;
        if(!captured&&!(wp&MK_LBUTTON))down=0;    // released outside the window
        if(captured&&down>=THUMBS&&down<THUMBS+PANES){drag_thumb(down-THUMBS,y);return 0;}
        if(captured&&drags(down)){
            if(abs(pointerX-startX)>3)moved=1;
            if(down<FLAGS)xclick=pointerX;
            post(FRAME);
            return 0;
        }
        int id=target(x,y);
        if(id!=hover||id==WAVE)post(FRAME);
        aim(id);
        TRACKMOUSEEVENT t={sizeof(t),TME_LEAVE,w,0};TrackMouseEvent(&t);
        SetCursor(LoadCursorW(NULL,id==HANDLE_A||id==HANDLE_B?IDC_SIZEWE:id&&!(id>=THUMBS&&id<THUMBS+PANES)?IDC_HAND:IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE:aim(0);resting=-1;post(FRAME);return 0;
    case WM_MOUSEWHEEL:{
        if(LOWORD(wp)&MK_CONTROL){post(GET_WHEEL_DELTA_WPARAM(wp)>0?BIGGER:SMALLER);return 0;}
        POINT pt={x,y};ScreenToClient(w,&pt);
        manualUntil=now_ms()+2500;hide_hint();
        wheel(pt,GET_WHEEL_DELTA_WPARAM(wp));return 0;
    }
    case WM_RBUTTONUP:{
        int id=target(x,y);xclick=dp(x);yclick=dp(y);
        if(id&&id<THUMBS+100&&id>=THUMBS)return 0;
        if(id)post(RIGHT+id);
        return 0;
    }
    case WM_LBUTTONDBLCLK:    // A double click still counts as another click.
    case WM_LBUTTONDOWN:
        down=target(x,y);moved=0;pressedAt=inputAt;
        hide_hint();claim_at(x,y);
        startX=xclick=pointerX=dp(x);yclick=pointerY=dp(y);
        if(down>=THUMBS&&down<THUMBS+PANES){
            Pane *p=&pane[down-THUMBS];
            int size=thumb_size(p);
            double top=p->view.top+(limit_of(p)>0?(height_of(p)-size)*p->at/limit_of(p):0);
            grab=y>=top&&y<top+size?(int)(y-top):size/2;
            SetCapture(w);drag_thumb(down-THUMBS,y);
        }else if(down==WAVE||down==HANDLE_A||down==HANDLE_B){edge=down;down=WAVE;SetCapture(w);}
        else if(drags(down))SetCapture(w);
        post(FRAME);return 0;
    case WM_LBUTTONUP:{
        int id=target(x,y),was=down;
        inputAt=pressedAt;
        xclick=dp(x);yclick=dp(y);
        if(was==WAVE&&abs(xclick-startX)>3)moved=1;
        down=0;
        if(GetCapture()==w)ReleaseCapture();
        if(was==WAVE){pointerX=xclick;if(edge==WAVE||moved)post(WAVE);}
        else if(drags(was))post(was);
        else if(was==MINIMIZE&&id==was)ShowWindow(w,SW_MINIMIZE);
        else if(was==MAXIMIZE&&id==was)ShowWindow(w,IsZoomed(w)?SW_RESTORE:SW_MAXIMIZE);
        else if(was==SHUT&&id==was)SendMessageW(w,WM_CLOSE,0,0);
        else if(id&&was==id&&!(id>=THUMBS&&id<THUMBS+PANES))post(id);
        post(FRAME);return 0;
    }
    case WM_CAPTURECHANGED:if(down&&(HWND)lp!=w){down=0;post(FRAME);}return 0;
    case WM_DROPFILES:{
        UINT len=DragQueryFileW((HDROP)wp,0,selected,32768);
        DragFinish((HDROP)wp);if(len)post(DROPPED);return 0;
    }
    case WM_COMMAND:{
        int i=0,code=HIWORD(wp);
        while(i<FIELDS&&field[i]!=(HWND)lp)i++;
        if(i==FIELDS)return 0;
        if(code==EN_CHANGE){
            if(i==LYRICS)page_changed();else InvalidateRect((HWND)lp,NULL,TRUE);
            if(!setting)post(i==LYRICS?WROTE:i==TITLE?TITLED:i==SEARCH?SEARCHED:i==FILTER?FILTERED:NOTED);
        }else if(code==EN_SETFOCUS||code==EN_KILLFOCUS||code==EN_VSCROLL){
            post(FRAME);
            if(i==LYRICS)InvalidateRect(field[LYRICS],NULL,FALSE);
        }
        if(code==EN_SETFOCUS)lastField=(HWND)lp;
        return 0;
    }
    case WM_NOTIFY:if(!setting&&((NMHDR*)lp)->code==EN_SELCHANGE)post(CARET);return 0;
    // Coming back from another program continues in the same text field, or with the beat.
    case WM_SETFOCUS:
        if(!mode&&lastField!=w)SetFocus(lastField&&IsWindowVisible(lastField)?lastField:field[LYRICS]);
        post(mode==2?GLANCE:FRAME);return 0;
    case WM_CHAR:if(mode==2&&wp>' ')post(TYPED+(int)wp);return 0;
    case WM_KILLFOCUS:post(FRAME);return 0;
    case WM_CLOSE:closing=1;post(CLOSED);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
static HICON icon(int metric){
    int size=GetSystemMetrics(metric);
    return LoadImageW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(1),IMAGE_ICON,size,size,LR_DEFAULTCOLOR);
}
// An older VẦN that is still open saves its songs and makes room for a newer one.
static int make_room(HWND old,int always){
    DWORD_PTR theirs=0;DWORD id=0;
    if(!SendMessageTimeoutW(old,WM_APP+3,0,0,SMTO_ABORTIFHUNG,3000,&theirs))return !IsWindow(old);
    if(!always&&(int)theirs>=version)return 0;
    GetWindowThreadProcessId(old,&id);
    HANDLE p=OpenProcess(SYNCHRONIZE,FALSE,id);
    if(!p)return !IsWindow(old);
    PostMessageW(old,WM_CLOSE,0,0);
    int gone=WaitForSingleObject(p,20000)==WAIT_OBJECT_0;
    CloseHandle(p);return gone;
}
// Only one VẦN works on the songs. Returns 0 when that is another one, which comes to the front.
static int alone(const wchar_t *name,const wchar_t *class,int leave){
    HWND prev=NULL;
    for(int i=0;i<200;i++){
        HANDLE lock=CreateMutexW(NULL,FALSE,name);
        if(!lock||GetLastError()!=ERROR_ALREADY_EXISTS)return 1;       // Windows takes the lock back at the end
        CloseHandle(lock);
        // Out of sight it is just opening, or it has closed and still saves.
        prev=FindWindowW(class,NULL);
        if(!prev||!IsWindowVisible(prev))Sleep(100);
        else if(!make_room(prev,leave))break;
    }
    if(!prev)return 1;     // twenty seconds without a window: that one is not coming back
    if(!testing){if(IsIconic(prev))ShowWindow(prev,SW_RESTORE);SetForegroundWindow(prev);}
    return 0;
}
// Returns 1 when the window is ready, 2 when Windows wants VẦN to be removed, 3 when an older VẦN wants to see whether
// this one runs here, 0 when another copy goes on, and -1 when something is missing.
int win_init(int number){
    version=number;int leave=asked_for(L"/remove",NULL),expected=0;
    checking=asked_for(L"/check",&expected);
    if(checking&&expected!=number)ExitProcess(3);      // not the version it is said to be
    STARTUPINFOW info={.cb=sizeof(info)};GetStartupInfoW(&info);
    hidden=checking||((info.dwFlags&STARTF_USESHOWWINDOW)&&info.wShowWindow==SW_HIDE);
    // Tests have windows of another kind, and a test of two copies has a kind of its own.
    wchar_t mark[8]=L"",class[32]=L"VanBloodWindow",name[64]=L"Local\\VanBloodNotebook_2026_v1";
    testing=hidden&&GetEnvironmentVariableW(L"VAN_TEST_PROFILE",mark,8);
    if(testing){swprintf_s(class,32,L"VanBloodQA%ls",*mark==L'1'?L"":mark);swprintf_s(name,64,L"Local\\%ls",class);}
    if(testing&&GetEnvironmentVariableW(L"VAN_TEST_VERSION",mark,8))version=_wtoi(mark);
    guest=checking||GetEnvironmentVariableW(L"VAN_TEST_MANY",NULL,0)!=0;
    update_start(version);
    if(checking){wcscpy_s(class,32,L"VanBloodCheck");SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);}
    if(!guest&&!alone(name,class,leave))return 0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    dpi=screenDpi=GetDpiForSystem();
    if(!checking)watch_errors(version);
    if(!leave&&!checking&&(!guest||testing))home_start(version);
    HINSTANCE inst=GetModuleHandleW(NULL);
    app=ConvertThreadToFiberEx(NULL,FIBER_FLAG_FLOAT_SWITCH);
    pump=CreateFiberEx(0,4<<20,FIBER_FLAG_FLOAT_SWITCH,run,NULL);
    if(!app||!pump||!LoadLibraryW(L"Msftedit.dll"))return -1;
    OleInitialize(NULL);
    load_fonts();
    paper=CreateSolidBrush(rgb(PAPER));ink=CreateSolidBrush(rgb(INK));
    WNDCLASSW c={.style=CS_DBLCLKS,.hInstance=inst,.hbrBackground=ink,.hIcon=icon(SM_CXICON),
        .lpszClassName=class,.lpfnWndProc=proc,.hCursor=LoadCursorW(NULL,IDC_ARROW)};
    if(!RegisterClassW(&c))return -1;
    root=CreateWindowExW(WS_EX_ACCEPTFILES|(testing?(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW):0),c.lpszClassName,L"VẦN",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        0,0,px(1360),px(860),NULL,NULL,inst,NULL);
    if(!root)return -1;
    SendMessageW(root,WM_SETICON,ICON_SMALL,(LPARAM)icon(SM_CXSMICON));
    BOOL yes=TRUE;DwmSetWindowAttribute(root,20,&yes,sizeof(yes));
    ImmAssociateContext(root,NULL);    // no input method may swallow the Space that plays the beat
    for(int i=0;i<FIELDS;i++)if(i==BEAT)field[i]=root;else{
        DWORD style=i==LYRICS?ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN|ES_NOHIDESEL:i==NOTES?ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN:ES_AUTOHSCROLL;
        field[i]=CreateWindowExW(0,i==LYRICS?MSFTEDIT_CLASS:L"EDIT",L"",WS_CHILD|style,0,0,0,0,root,(HMENU)(intptr_t)(71+i),inst,NULL);
        if(!field[i])return -1;
        if(i==LYRICS){page_start();RevokeDragDrop(field[i]);}     // dropped files belong to the window
        else{
            SendMessageW(field[i],EM_SETLIMITTEXT,i==TITLE?90:i==NOTES?200000:60,0);
            boxProc=(WNDPROC)SetWindowLongPtrW(field[i],GWLP_WNDPROC,(LONG_PTR)box);
        }
        dress(i);
    }
    lastField=field[LYRICS];
    return checking?3:leave?2:1;
}
static int maximized;
// The size the window had last time, in 96 DPI units, or 0 for the usual one.
void win_shape(int w,int h,int full){
    MONITORINFO info={.cbSize=sizeof(info)};
    GetMonitorInfoW(MonitorFromPoint((POINT){0},MONITOR_DEFAULTTOPRIMARY),&info);
    RECT a=info.rcWork;
    int most=a.right-a.left,tall=a.bottom-a.top;
    int width=min(most,w>0?px(w):min(px(1440),most*92/100)),height=min(tall,h>0?px(h):min(px(920),tall*92/100));
    // Tests stay off the desktop.
    SetWindowPos(root,NULL,testing?-12000:(a.left+a.right-width)/2,testing?-12000:(a.top+a.bottom-height)/2,width,height,SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    maximized=full;
}
void win_show(int on){ShowWindow(root,!on?SW_HIDE:hidden?SW_SHOWNA:SW_SHOW);}
int win_metric(int key){
    RECT r;
    switch(key){
    case 0:GetClientRect(root,&r);return dp(r.right);
    case 1:GetClientRect(root,&r);return dp(r.bottom);
    case 2:return xclick;
    case 3:return hover;
    case 4:return pointerX;
    case 5:return down;
    case 6:return moved;
    case 7:return startX;
    case 8:return edge;
    case 9:return holder();
    case 10:return yclick;
    case 11:return pointerY;
    case 12:return IsZoomed(root)!=0;
    case 13:case 14:{
        WINDOWPLACEMENT at={.length=sizeof(at)};GetWindowPlacement(root,&at);
        return key==13?dp(at.rcNormalPosition.right-at.rcNormalPosition.left):dp(at.rcNormalPosition.bottom-at.rcNormalPosition.top);
    }
    case 15:return altShown;
    case 18:return menu_shown();
    case 20:return keysDone;
    case 21:return (int)min(5000,max(0,now_ms()-handedAt));
    // Tests skip the question for a code, except those that are about it.
    case 22:return testing&&!GetEnvironmentVariableW(L"VAN_TEST_GATE",NULL,0);
    case 19:return MulDiv(GetSystemMetrics(SM_CXSCREEN),96,screenDpi);
    case 23:return win_update(0,NULL,0);       // for tests
    }
    return 0;
}
void win_begin(void){
    RECT r;GetClientRect(root,&r);
    double now=now_ms();
    step=max(1,min(34,now-frameAt));frameAt=now;
    redraw=moving=nhit=nclaim=tipsUsed=0;
    for(int i=0;i<PANES;i++)pane[i].view=(RECT){0};
    for(int i=0;i<48;i++)eased[i].at=toward(eased[i].at,eased[i].goal);
    step_fades();
    frame_begin(r.right,r.bottom);
}
// Keep the window cloaked until every part has painted, so no white frame flashes up.
static void appear(void){
    BOOL cloak=TRUE;DwmSetWindowAttribute(root,DWMWA_CLOAK,&cloak,sizeof(cloak));
    ShowWindow(root,maximized?SW_SHOWMAXIMIZED:SW_SHOW);SetFocus(mode?root:field[LYRICS]);
    RedrawWindow(root,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    cloak=FALSE;DwmSetWindowAttribute(root,DWMWA_CLOAK,&cloak,sizeof(cloak));
}
void win_end(void){
    frame_end(root);
    // Text fields follow at once. What they uncover has its new picture already.
    int any=0;
    for(int i=0;i<FIELDS;i++)if(shifted[i]){
        SetWindowPos(field[i],NULL,placed[i].left,placed[i].top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        shifted[i]=0;any=1;
    }
    if(any)UpdateWindow(root);
    frameDone=now_ms();
    if(!hidden&&!IsWindowVisible(root))appear();
    // Rows can slide under a resting pointer.
    if(resting!=-1&&!down&&flips<3){
        int id=target(GET_X_LPARAM(resting),GET_Y_LPARAM(resting));
        if(id!=hover){aim(id);flips++;post(FRAME);}
    }
}
static RECT spot(int x,int y,int w,int h){
    RECT r={px(x),frame_y(y),px(x+w),frame_y(y+h)};
    if(w<=3)r.right=r.left+px(w);     // thin lines keep one thickness at any display scale
    if(h<=3)r.bottom=r.top+px(h);
    return r;
}
// from and to are the colours at the top and at the bottom, or at the left and right edge.
// A negative colour paints nothing, so that only the click remains.
static void fill(int x,int y,int w,int h,int radius,int from,int to,int across,int rim,int id){
    RECT r=spot(x,y,w,h),view=frame_clip();
    if(from>=0)frame_fill((float)r.left,(float)r.top,(float)(r.right-r.left),(float)(r.bottom-r.top),radius*dpi/96.f,from,to,across,rim);
    if(id&&IntersectRect(&r,&r,&view))add_hit(r,id);
}
void win_fill(int x,int y,int w,int h,int radius,int from,int to,int across,int id){fill(x,y,w,h,radius,from,to,across,0,id);}
void win_box(int x,int y,int w,int h,int radius,int color,int id){win_fill(x,y,w,h,radius,color,color,0,id);}
// A panel whose outline is equally thick on every side. Its colour runs from top to bottom.
void win_frame(int x,int y,int w,int h,int radius,int edge,int from,int to,int id){
    fill(x,y,w,h,radius,edge,edge,0,px(1)+1,id);
    float line=(float)px(1),left=px(x)+line,top=frame_y(y)+line;
    frame_fill(left,top,px(x+w)-line-left,frame_y(y+h)-line-top,radius*dpi/96.f-line,from,to,0,0);
}
void win_halo(int x,int y,int w,int h,int radius,int soft,int drop,int color,int strength){
    RECT r=spot(x,y,w,h);
    frame_halo((float)r.left,(float)r.top,(float)(r.right-r.left),(float)(r.bottom-r.top),radius*dpi/96.f,px(soft),px(drop),color,strength);
}
// A click in this part of the window gives field i the keyboard. The last claim wins.
void win_claim(int i,int x,int y,int w,int h){
    if(nclaim<8)claim[nclaim++]=(Hit){{px(x),px(y),px(x+w),px(y+h)},i,-1};
}
void win_place(int i,int x,int y,int w,int h){
    RECT want={px(x),px(y),px(x+w),px(y+h)};
    int visible=(GetWindowLongW(field[i],GWL_STYLE)&WS_VISIBLE)!=0;
    if(w<=0||h<=0){if(visible)ShowWindow(field[i],SW_HIDE);return;}
    if(!EqualRect(&want,&placed[i])){
        int w0=placed[i].right-placed[i].left,h0=placed[i].bottom-placed[i].top,w1=want.right-want.left,h1=want.bottom-want.top;
        placed[i]=want;
        if(visible&&w0==w1&&h0==h1){shifted[i]=1;return;}
        shifted[i]=0;
        SetWindowPos(field[i],NULL,want.left,want.top,w1,h1,SWP_NOZORDER|SWP_NOACTIVATE);
        // A smaller RichEdit keeps old pixels in its last column, and its lower edge fades out.
        if(i==LYRICS)page_resized(w0!=w1);
    }
    if(!visible)ShowWindow(field[i],SW_SHOWNA);
}
void win_set(int i,Bytes p,size_t n){
    HWND w=field[i];
    wchar_t *s=wide(p,n);
    setting=1;
    if(i==LYRICS)SendMessageW(w,WM_SETREDRAW,FALSE,0);
    SetWindowTextW(w,s);
    if(i==LYRICS)page_reset(!n);
    SendMessageW(w,EM_SETSEL,0,0);
    SendMessageW(w,EM_SCROLLCARET,0,0);
    if(i==LYRICS){SendMessageW(w,WM_SETREDRAW,TRUE,0);InvalidateRect(w,NULL,FALSE);}
    setting=0;free(s);
}
void win_focus(int i){
    give(i);
    if(i!=LYRICS&&i!=BEAT&&i!=NOTES)SendMessageW(field[i],EM_SETSEL,0,-1);
}
// Another view covers the text fields: its keys work like buttons.
void win_mode(int now){
    if(now==mode)return;
    mode=now;
    if(!now)give(LYRICS);
    else if(!hidden)SetFocus(root);
}
// 0 title, 1 lyrics, 2 chosen path, 3 selected words, 4 the same or the word at the caret,
// 5 the date and time, 6 rhyme search, 7 song filter, 8 notes, 9 the clipboard.
size_t win_read(int i,unsigned char *p,size_t n){
    static wchar_t *text;static int room;
    wchar_t *s;
    int len=0;
    if(i==1)s=document(&len);
    else if(i==2){s=selected;len=(int)wcslen(s);}
    else if(i==5){
        static wchar_t clock[32];SYSTEMTIME t;GetLocalTime(&t);
        swprintf_s(clock,32,L"%02d/%02d · %02d:%02d",t.wDay,t.wMonth,t.wHour,t.wMinute);
        s=clock;len=(int)wcslen(s);
    }
    else if(i==9){
        // Asked twice, for the size and for the words, which must not change in between.
        static wchar_t *found;
        if(!n){free(found);found=clip_text();}
        s=found;len=s?(int)min(4000,wcslen(s)):0;
    }
    else{
        HWND w=field[i==0?TITLE:i==6?SEARCH:i==7?FILTER:NOTES];
        int need=max(4096,GetWindowTextLengthW(w)*2+8);
        if(need>room){room=need;free(text);text=malloc((size_t)room*2*sizeof(*text));if(!text)abort();}
        len=i==3||i==4?page_words(i==4,text,min(room,2000)):GetWindowTextW(w,text,room/2);
        s=text;
        // An accent stored apart from its vowel would lead to the wrong rhymes.
        int joined=len>0?FoldStringW(MAP_PRECOMPOSED,s,len,text+room,room):0;
        if(joined){s=text+room;len=joined;}
    }
    return len>0?(size_t)WideCharToMultiByte(CP_UTF8,0,s,len,(char*)p,(int)n,NULL,NULL):0;
}
// Where a button of the last frame stands: 0 left, 1 top, 2 right, 3 bottom, or -1.
int win_spot(int id,int side){
    for(int i=nhit-1;i>=0;i--)if(hit[i].id==id){RECT r=hit[i].area;return dp(side==0?r.left:side==1?r.top:side==2?r.right:r.bottom);}
    return -1;
}
// Rows of "number<tab>icon<tab>label<tab>keys". right 1: the corner is the menu's right edge,
// 2: it is the lower edge, 3: both.
void win_menu(int x,int y,int right,Bytes p,size_t n){
    wchar_t *items=wide(p,n);
    POINT corner={px(x),px(y)};ClientToScreen(root,&corner);
    menu_open(root,hidden,corner,right,items);
    free(items);post(FRAME);
}
void win_toast(int cx,int bottom,Bytes p,size_t n){
    wchar_t *s=wide(p,n);
    POINT at={px(cx),px(bottom)};ClientToScreen(root,&at);
    if(n)toast_show(root,hidden,at.x,at.y,s);else toast_hide();
    free(s);
}
// Tests use the window title instead of the clipboard, which belongs to the person at the computer.
wchar_t *clip_text(void){
    wchar_t *out=NULL;
    if(testing){
        int n=GetWindowTextLengthW(root)+1;
        out=calloc((size_t)n,sizeof(*out));if(out)GetWindowTextW(root,out,n);
        return out;
    }
    if(!IsClipboardFormatAvailable(CF_UNICODETEXT)||!OpenClipboard(root))return NULL;
    HANDLE data=GetClipboardData(CF_UNICODETEXT);
    const wchar_t *text=data?GlobalLock(data):NULL;
    if(text){out=_wcsdup(text);GlobalUnlock(data);}
    CloseClipboard();
    return out;
}
int win_copy(Bytes p,size_t n){
    wchar_t *s=wide(p,n);size_t len=wcslen(s);
    if(testing){int done=SetWindowTextW(root,s);free(s);return done;}
    HGLOBAL data=GlobalAlloc(GMEM_MOVEABLE,(len*2+1)*sizeof(*s));
    int ok=0;
    if(data&&OpenClipboard(root)){
        wchar_t *to=GlobalLock(data);
        for(size_t i=0;i<len;i++){if(s[i]==10&&(!i||s[i-1]!=13))*to++=13;*to++=s[i];}
        *to=0;GlobalUnlock(data);
        EmptyClipboard();ok=SetClipboardData(CF_UNICODETEXT,data)!=NULL;
        CloseClipboard();
    }
    if(!ok&&data)GlobalFree(data);
    free(s);return ok;
}
// Show a file in its folder.
void win_explore(Bytes p,size_t n){
    if(testing)return;
    wchar_t *s=wide(p,n),*line=calloc(n+16,sizeof(*line));if(!line)abort();
    swprintf_s(line,n+16,L"/select,\"%ls\"",s);
    ShellExecuteW(root,L"open",L"explorer.exe",line,NULL,SW_SHOWNORMAL);
    free(line);free(s);
}
// A web page or a folder.
void win_browse(Bytes p,size_t n){
    wchar_t *s=wide(p,n);
    if(!testing)ShellExecuteW(root,L"open",s,NULL,NULL,SW_SHOWNORMAL);
    free(s);
}
// 0 opens a beat, 1 saves a text file under the given name, 2 shows a notice and 3 asks a question.
int win_dialog(int kind,Bytes p,size_t n){
    if(checking)return 0;
    wchar_t *s=wide(p,n);
    if(kind>=2){
        int answer=popup_message(root,hidden,s,kind==3);
        free(s);post(FRAME);return answer;
    }
    for(wchar_t *c=s;*c;c++)if(wcschr(L"\\/:*?\"<>|",*c))*c=L'-';
    wcsncpy_s(selected,32768,s,_TRUNCATE);
    const wchar_t *dot=wcsrchr(selected,L'.');
    wchar_t ending[8]=L"txt",filter[128]={0};
    if(kind&&dot)wcsncpy_s(ending,8,dot+1,_TRUNCATE);
    swprintf_s(filter,128,L"%ls (*.%ls)|*.%ls|",!_wcsicmp(ending,L"lrc")?L"Lời theo giờ":!_wcsicmp(ending,L"srt")?L"Phụ đề":L"Văn bản",ending,ending);
    for(wchar_t *c=filter;*c;c++)if(*c==L'|')*c=0;
    free(s);
    if(testing){            // no dialog may appear on the desktop, so tests name the file beforehand
        wchar_t name[300];wcsncpy_s(name,300,selected,_TRUNCATE);
        if(!GetEnvironmentVariableW(kind?L"VAN_TEST_SAVE":L"VAN_TEST_OPEN",selected,32000))return 0;
        if(kind){wcscat_s(selected,32768,L"\\");wcscat_s(selected,32768,name);}
        return 1;
    }
    OPENFILENAMEW of={.lStructSize=sizeof(of),.hwndOwner=root,.lpstrFile=selected,.nMaxFile=32768,
      .lpstrFilter=kind?filter:L"Beat (mp3, wav, m4a, flac, wma)\0*.mp3;*.wav;*.m4a;*.aac;*.flac;*.wma;*.mp4\0Mọi tệp\0*.*\0",
      .lpstrDefExt=kind?ending:NULL,.Flags=OFN_NOCHANGEDIR|OFN_EXPLORER|OFN_PATHMUSTEXIST|(kind?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST)};
    return kind?GetSaveFileNameW(&of):GetOpenFileNameW(&of);
}
