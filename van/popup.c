// Questions, menus, hints and short messages. Each one is a layered window of its own, so round
// corners and the soft shadow blend with whatever is behind, also outside the main window.
#include "van.h"
#include <math.h>
#include <dwmapi.h>
#define ROWS 40
#define ROW 34
enum { ASK, MENU, HINT, TOAST, KINDS };
typedef struct { int id,icon,danger,line,title; wchar_t *label,*keys; RECT box; } Row;
typedef struct {
    HWND window,owner;
    Canvas art;
    BYTE *cover;
    int kind,w,h,margin;           // panel size and shadow width, pixels
    int count,hot,pressed,done,answer,alpha,leaving,action;
    double stay,tick;       // milliseconds left before it goes by itself, and when they were counted last
    wchar_t *text,*head,*note;
    Row row[ROWS];
    RECT headBox,noteBox;
} Popup;
static Popup *open_[KINDS];

static float outline(float x,float y,float w,float h,float r){
    float qx=fabsf(x-w/2)-(w/2-r),qy=fabsf(y-h/2)-(h/2-r);
    return (qx>0&&qy>0?sqrtf(qx*qx+qy*qy):max(qx,qy))-r;
}
static float corner(Popup *p){return (float)px(p->kind==HINT?8:p->kind==TOAST?13:12);}
static void shape_cover(Popup *p){
    float r=corner(p),soft=(float)max(1,p->margin*45/100);
    for(int j=0;j<p->art.h;j++)for(int i=0;i<p->art.w;i++){
        float x=i+.5f-p->margin,y=j+.5f-p->margin;
        float in=max(0,min(1,.5f-outline(x,y,(float)p->w,(float)p->h,r)));
        float d=max(0,outline(x,y-p->margin/6,(float)p->w,(float)p->h,r));
        p->cover[j*p->art.w+i]=(BYTE)(255*(in+(1-in)*.5f*expf(-d*d/(soft*soft))));
    }
}
static void present(Popup *p,int alpha){
    POINT from={0,0};SIZE size={p->art.w,p->art.h};
    BLENDFUNCTION mix={AC_SRC_OVER,0,(BYTE)alpha,AC_SRC_ALPHA};
    p->alpha=alpha;
    UpdateLayeredWindow(p->window,NULL,NULL,&size,p->art.dc,&from,0,&mix,ULW_ALPHA);
}
static int icon_of(const wchar_t *s){return s&&*s?*s:0;}
static void draw(Popup *p){
    Canvas *c=&p->art;
    RECT all={0,0,c->w,c->h};
    float m=(float)p->margin,r=corner(p),line=(float)px(1);
    // Everything starts on black, so edge pixels come out premultiplied.
    draw_shape(c,all,-2,-2,c->w+4.f,c->h+4.f,0,0);
    draw_shape(c,all,m,m,(float)p->w,(float)p->h,r,0x3a3d49);
    draw_grade(c,all,m+line,m+line,p->w-2*line,p->h-2*line,r-line,0x252832,0x1e2028);
    if(p->kind==ASK){
        draw_label(c,all,p->headBox,17,SEMIBOLD,0xf5f5f7,3,p->head);
        if(p->note&&*p->note)draw_label(c,all,p->noteBox,14,REGULAR,0xa9adb9,3,p->note);
    }else if(p->kind==HINT){
        RECT box={p->margin+px(10),p->margin,p->margin+p->w-px(10),p->margin+p->h};
        draw_label(c,all,box,12,MEDIUM,0xe9eaf0,0,p->head);
        if(p->note)draw_label(c,all,box,12,MEDIUM,0x9196a5,2,p->note);
    }else if(p->kind==TOAST){
        RECT box={p->margin+px(16),p->margin,p->margin+p->w-px(16),p->margin+p->h};
        draw_label(c,all,box,14,MEDIUM,0xf0f1f5,0,p->head);
    }
    for(int i=0;i<p->count;i++){
        Row *q=&p->row[i];RECT b=q->box;
        int hot=i==p->hot,down=i==p->pressed&&hot;
        float w=(float)(b.right-b.left),h=(float)(b.bottom-b.top);
        if(p->kind==ASK){
            int act=i==p->count-1,danger=act&&p->count>1,fill=act?danger?0xe5674f:GOLD:0x30333e;
            if(hot)fill=blend(fill,0xffffff,down?0:30);
            if(down)fill=blend(fill,0,34);
            draw_shape(c,all,(float)b.left,(float)b.top,w,h,9*line,fill);
            if(hot&&!down)draw_shape(c,all,b.left+6*line,b.bottom+3*line,w-12*line,2*line,line,blend(0x1e2028,fill,150));
            draw_label(c,all,b,14,SEMIBOLD,act&&!danger?0x101114:0xffffff,1,q->label);
        }else if(p->kind==TOAST){
            draw_shape(c,all,(float)b.left,(float)b.top,w,h,8*line,hot?0x4b4022:0x3a3320);
            draw_label(c,all,b,13,SEMIBOLD,GOLD,1,q->label);
        }else if(q->line)draw_shape(c,all,b.left+px(4)+0.f,(b.top+b.bottom)/2.f,w-px(8),line,0,0x353845);
        else if(q->title){RECT at=b;at.left+=px(12);at.right-=px(10);draw_label(c,all,at,12,MEDIUM,0x8a8f9e,0,q->label);}
        else{
            if(hot)draw_shape(c,all,(float)b.left,(float)b.top,w,h,7*line,down?0x3d4150:0x343744);
            int color=q->danger?0xff9a88:hot?0xffffff:0xe6e7ed;
            RECT at=b,ico={b.left+px(8),b.top,b.left+px(34),b.bottom};
            if(q->icon)draw_icon(c,all,ico,15,q->danger?0xff9a88:q->icon==0xe73e?GOLD:hot?0xffffff:0xa6aab7,q->icon);
            at.left+=px(42);at.right-=px(12);
            draw_label(c,all,at,14,REGULAR,color,0,q->label);
            if(q->keys&&*q->keys)draw_label(c,all,at,12,MEDIUM,hot?0xb4b8c4:0x7b8090,2,q->keys);
        }
    }
    GdiFlush();c->busy=0;
    for(int i=0;i<c->w*c->h;i++)c->bits[i]=(c->bits[i]&0xffffff)|(DWORD)p->cover[i]<<24;
    present(p,p->alpha);
}
static int find(Popup *p,int x,int y){
    for(int i=0;i<p->count;i++)if(!p->row[i].line&&!p->row[i].title&&PtInRect(&p->row[i].box,(POINT){x,y}))return i;
    return -1;
}
static void finish(Popup *p,int answer){if(!p->done){p->done=1;p->answer=answer;}}
static void aim(Popup *p,int by){
    int i=p->hot;
    for(int k=0;k<p->count;k++){
        i=i<0&&by<0?p->count-1:(i+by+p->count)%p->count;
        if(!p->row[i].line&&!p->row[i].title)break;
    }
    p->hot=i;draw(p);
}
static void drop(Popup *p){
    if(!p)return;
    if(open_[p->kind]==p)open_[p->kind]=NULL;
    HWND w=p->window;p->window=NULL;
    if(w){SetWindowLongPtrW(w,GWLP_USERDATA,0);DestroyWindow(w);}
    canvas_free(&p->art);
    free(p->cover);free(p->text);free(p);
}
static LRESULT CALLBACK popup(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    Popup *p=(Popup*)GetWindowLongPtrW(w,GWLP_USERDATA);
    int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp);
    if(p&&!p->done)switch(msg){
    case WM_SETCURSOR:return TRUE;
    case WM_APP+1:for(int i=0;i<p->count;i++)if(testing&&p->row[i].id==(int)wp)return PACK(p->row[i].box);return 0;
    case WM_MOUSEACTIVATE:if(p->kind!=ASK)return MA_NOACTIVATE;break;
    case WM_TIMER:{
        // Fade in, stay for a while, fade out. A computer that hangs for seconds does not use up the time to read it.
        double now=now_ms(),passed=min(250,now-p->tick);
        p->tick=now;
        if(p->leaving){
            int a=p->alpha-28;
            if(a<=0){drop(p);return 0;}
            present(p,a);
        }else if(p->alpha<255)present(p,min(255,p->alpha+(p->kind==TOAST?32:64)));
        else if(p->stay<=0)KillTimer(w,1);
        else if(p->hot<0&&(p->stay-=passed)<=0)p->leaving=1;
        return 0;
    }
    case WM_MOUSEMOVE:{
        int i=find(p,x,y);
        SetCursor(LoadCursorW(NULL,i>=0?IDC_HAND:IDC_ARROW));
        if(i!=p->hot&&(i>=0||p->kind!=ASK)){p->hot=i;draw(p);}
        TRACKMOUSEEVENT t={sizeof(t),TME_LEAVE,w,0};TrackMouseEvent(&t);
        return 0;
    }
    case WM_MOUSELEAVE:if(p->kind!=ASK&&p->hot>=0){p->hot=-1;draw(p);}return 0;
    case WM_LBUTTONDOWN:p->pressed=find(p,x,y);draw(p);return 0;
    case WM_LBUTTONUP:{
        int i=find(p,x,y),was=p->pressed;
        p->pressed=-1;
        if(p->kind==ASK){if(i>=0&&i==was)finish(p,i);else draw(p);}
        else if(i>=0&&(i==was||p->kind==MENU)){int id=p->row[i].id;drop(p);post(id);}
        return 0;
    }
    case WM_KEYDOWN:
        if(p->kind!=ASK)break;
        if(wp==VK_ESCAPE)finish(p,-1);
        // A key that was already down when the question opened is not an answer.
        else if(wp==VK_RETURN||wp==VK_SPACE){if(!(lp&1<<30))finish(p,p->hot);}
        else if(wp==VK_LEFT||wp==VK_UP)aim(p,-1);
        else if(wp==VK_RIGHT||wp==VK_DOWN||wp==VK_TAB)aim(p,1);
        return 0;
    case WM_CLOSE:finish(p,-1);return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
static wchar_t *cut(wchar_t *s,wchar_t at){
    wchar_t *next=s?wcschr(s,at):NULL;
    if(next)*next++=0;
    return next;
}
static Popup *start(int kind,HWND owner,const wchar_t *text){
    Popup *p=calloc(1,sizeof(*p));
    if(!p||!(p->text=_wcsdup(text)))abort();
    p->kind=kind;p->owner=owner;p->hot=p->pressed=p->answer=-1;
    canvas_size(&p->art,8,8);
    return p;
}
static void show(Popup *p,int quiet,int x,int y){
    static int known;
    HINSTANCE inst=GetModuleHandleW(NULL);
    if(!known){
        WNDCLASSW c={.lpfnWndProc=popup,.hInstance=inst,.lpszClassName=L"VanPopup"};
        known=RegisterClassW(&c)!=0;
    }
    if(!quiet){
        MONITORINFO info={.cbSize=sizeof(info)};
        GetMonitorInfoW(MonitorFromPoint((POINT){x,y},MONITOR_DEFAULTTONEAREST),&info);
        x=max(info.rcWork.left+px(4),min(info.rcWork.right-p->w-px(4),x));
        y=max(info.rcWork.top+px(4),min(info.rcWork.bottom-p->h-px(4),y));
    }
    canvas_size(&p->art,p->w+2*p->margin,p->h+2*p->margin);
    p->cover=malloc((size_t)p->art.w*p->art.h);if(!p->cover)abort();
    shape_cover(p);
    p->window=CreateWindowExW(WS_EX_LAYERED|WS_EX_TOOLWINDOW|(p->kind==HINT?WS_EX_TRANSPARENT:0)|(quiet||p->kind!=ASK?WS_EX_NOACTIVATE:0),
        L"VanPopup",L"VẦN",WS_POPUP,x-p->margin,y-p->margin,p->art.w,p->art.h,p->owner,NULL,inst,NULL);
    if(!p->window)return;
    SetWindowLongPtrW(p->window,GWLP_USERDATA,(LONG_PTR)p);
    p->alpha=quiet?255:0;
    draw(p);
    ShowWindow(p->window,quiet||p->kind!=ASK?SW_SHOWNA:SW_SHOW);
    p->tick=now_ms();
    if(p->kind!=ASK&&(!quiet||p->stay>0))SetTimer(p->window,1,15,NULL);
}
// The text holds a heading, an explanation and the label of the action, one per line.
int popup_message(HWND owner,int quiet,const wchar_t *text,int question){
    if(!owner)return MessageBoxW(NULL,text,L"VẦN",MB_OK|MB_ICONWARNING)==0;
    if(IsIconic(owner)&&!quiet)ShowWindow(owner,SW_RESTORE);
    menu_close();hint_hide();
    Popup *p=start(ASK,owner,text);
    p->head=p->text;p->note=cut(p->head,L'\n');
    wchar_t *label=cut(p->note,L'\n');
    p->count=question?2:1;p->hot=p->count-1;
    p->row[0].label=question?L"Không":L"Đã hiểu";p->row[1].label=label?label:L"Đồng ý";
    p->margin=px(30);p->w=px(420);
    int pad=px(24),y=p->margin+pad,left=p->margin+pad,right=p->margin+p->w-pad;
    for(int i=0;i<2;i++){
        wchar_t *s=i?p->note:p->head;
        if(!s||!*s)continue;
        RECT r={left,y,right,y};
        SelectObject(p->art.dc,font(i?14:17,i?REGULAR:SEMIBOLD));
        DrawTextW(p->art.dc,s,-1,&r,DT_CALCRECT|DT_WORDBREAK|DT_EDITCONTROL|DT_NOPREFIX);
        r.right=right;y=r.bottom+px(i?0:4);
        if(i)p->noteBox=r;else p->headBox=r;
    }
    y+=px(20);
    for(int i=p->count-1,x=right;i>=0;i--){
        int wide_=max(px(96),text_width(p->art.dc,14,SEMIBOLD,p->row[i].label,(int)wcslen(p->row[i].label))+px(36));
        p->row[i].box=(RECT){x-wide_,y,x,y+px(38)};
        x-=wide_+px(10);
    }
    p->h=y+px(38)+pad-p->margin;
    RECT r;GetWindowRect(owner,&r);
    EnableWindow(owner,FALSE);
    show(p,quiet,(r.left+r.right-p->w)/2,(r.top+r.bottom-p->h)/2);
    if(p->window){
        if(!quiet){
            SetForegroundWindow(p->window);SetFocus(p->window);
            for(double from=now_ms(),t=0;t<1;t=(now_ms()-from)/110){
                present(p,(int)(255*(1-(1-t)*(1-t))));
                if(FAILED(DwmFlush()))break;
            }
            present(p,255);
        }
        MSG m;
        while(!p->done){
            int got=GetMessageW(&m,NULL,0,0);
            if(got<=0){if(!got)PostQuitMessage((int)m.wParam);break;}
            TranslateMessage(&m);DispatchMessageW(&m);
        }
    }
    int answer=p->answer;
    // Enable the owner first, or Windows activates some other program.
    EnableWindow(owner,TRUE);
    drop(p);
    return question&&answer==1;
}
// One row per line: number, icon, label and keys, split by tabs. "-" draws a line, number 0 a small
// heading, and "!" in front of a number warns. Choosing a row sends its number like a button would.
void menu_open(HWND owner,int quiet,POINT at,int right,const wchar_t *items){
    menu_close();hint_hide();
    Popup *p=start(MENU,owner,items);
    p->margin=px(22);p->w=px(180);
    int y=p->margin+px(6);
    for(wchar_t *s=p->text;s&&*s&&p->count<ROWS;){
        wchar_t *next=cut(s,L'\n');
        Row *q=&p->row[p->count++];
        if(*s==L'-'){q->line=1;q->box=(RECT){0,y,0,y+px(11)};y+=px(11);s=next;continue;}
        if(*s==L'!'){q->danger=1;s++;}
        wchar_t *icon=cut(s,L'\t');
        q->label=cut(icon,L'\t');q->keys=cut(q->label,L'\t');
        if(!q->label)q->label=L"";
        q->id=_wtoi(s);q->icon=icon_of(icon);q->title=!q->id;
        int high=px(q->title?28:ROW);
        q->box=(RECT){0,y,0,y+high};y+=high;
        int wide_=text_width(p->art.dc,q->title?12:14,q->title?MEDIUM:REGULAR,q->label,(int)wcslen(q->label))+px(q->title?40:74);
        if(q->keys&&*q->keys)wide_+=text_width(p->art.dc,12,MEDIUM,q->keys,(int)wcslen(q->keys))+px(26);
        p->w=max(p->w,min(px(460),wide_));
        s=next;
    }
    if(!p->count){drop(p);return;}
    for(int i=0;i<p->count;i++){p->row[i].box.left=p->margin+px(6);p->row[i].box.right=p->margin+p->w-px(6);}
    p->h=y+px(6)-p->margin;
    // Near the lower edge of the screen the menu opens upwards.
    MONITORINFO info={.cbSize=sizeof(info)};
    GetMonitorInfoW(MonitorFromPoint(at,MONITOR_DEFAULTTONEAREST),&info);
    if(right&2||(!quiet&&at.y+p->h>info.rcWork.bottom))at.y-=p->h;
    open_[MENU]=p;
    show(p,quiet,right&1?at.x-p->w:at.x,at.y);
}
void menu_close(void){drop(open_[MENU]);}
int menu_shown(void){return open_[MENU]!=NULL;}
// The main window keeps the keyboard while a menu is open. Returns 1 for what the menu has used.
int menu_message(MSG *m){
    Popup *p=open_[MENU];
    if(!p)return 0;
    if(m->message==WM_KEYDOWN||m->message==WM_SYSKEYDOWN){
        int key=(int)m->wParam;
        if(key==VK_DOWN||key==VK_TAB)aim(p,1);
        else if(key==VK_UP)aim(p,-1);
        else if(key==VK_RETURN||key==VK_SPACE){int id=p->hot>=0?p->row[p->hot].id:0;menu_close();if(id)post(id);}
        else if(key==VK_ESCAPE)menu_close();
        else{menu_close();return 0;}
        return 1;
    }
    int press=m->message==WM_LBUTTONDOWN||m->message==WM_RBUTTONDOWN||m->message==WM_NCLBUTTONDOWN||m->message==WM_MBUTTONDOWN||m->message==WM_LBUTTONDBLCLK;
    if(press&&m->hwnd!=p->window){menu_close();return m->message!=WM_NCLBUTTONDOWN&&m->message!=WM_RBUTTONDOWN;}
    if(m->message==WM_MOUSEWHEEL){menu_close();return 0;}
    return 0;
}
// "text" or "text<tab>keys", next to the button it explains.
void hint_show(HWND owner,RECT near_,const wchar_t *text){
    hint_hide();
    Popup *p=start(HINT,owner,text);
    p->head=p->text;p->note=cut(p->head,L'\t');
    p->margin=px(12);p->h=px(29);
    p->w=text_width(p->art.dc,12,MEDIUM,p->head,(int)wcslen(p->head))+px(20)+(p->note?text_width(p->art.dc,12,MEDIUM,p->note,(int)wcslen(p->note))+px(14):0);
    int y=near_.bottom+px(7);
    MONITORINFO info={.cbSize=sizeof(info)};
    GetMonitorInfoW(MonitorFromRect(&near_,MONITOR_DEFAULTTONEAREST),&info);
    if(y+p->h>info.rcWork.bottom-px(4))y=near_.top-px(7)-p->h;
    open_[HINT]=p;
    show(p,0,(near_.left+near_.right-p->w)/2,y);
}
void hint_hide(void){drop(open_[HINT]);}
// "text" or "text<tab>button<tab>number of the event that the button sends".
void toast_show(HWND owner,int quiet,int cx,int bottom,const wchar_t *text){
    toast_hide();
    Popup *p=start(TOAST,owner,text);
    p->head=p->text;
    wchar_t *label=cut(p->head,L'\t'),*id=cut(label,L'\t');
    p->margin=px(24);p->h=px(46);
    int first=text_width(p->art.dc,14,MEDIUM,p->head,(int)wcslen(p->head));
    p->w=min(px(620),first+px(34));p->stay=(label?6500:2800)*(testing?3:1);     // tests on a busy computer look later

    if(label&&id){
        int wide_=text_width(p->art.dc,13,SEMIBOLD,label,(int)wcslen(label))+px(26);
        p->w+=wide_+px(6);p->count=1;
        p->row[0]=(Row){.id=_wtoi(id),.label=label,.box={p->margin+p->w-wide_-px(8),p->margin+px(8),p->margin+p->w-px(8),p->margin+px(38)}};
    }
    open_[TOAST]=p;
    show(p,quiet,cx-p->w/2,bottom-p->h);
}
void toast_hide(void){drop(open_[TOAST]);}
