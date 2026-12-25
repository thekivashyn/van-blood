// The lyrics. A RichEdit holds plain text and does the editing. Its picture is repainted here with
// rhyme colours, section headings and the line that sounds, so none of that gets into the text.
#include "van.h"
#include <richedit.h>
#include <richole.h>
#include <tom.h>
#include <stdio.h>
#include <math.h>
#include <imm.h>
#define UNKNOWN INT_MIN
#define SELECTED 0x51452a
#define GUTTER 58                  // room for line numbers on the left
#define MARGIN 74                  // and for syllable counts on the right
enum { BLANK, LYRIC, HEADING };
// What the app has found out about a line. Offsets count UTF-16 units.
typedef struct { int at,top,kind,num,count,color,letter,time,span,spans; wchar_t name[40]; } Para;
typedef struct { int a,b,color,strong,known; RECT box[2]; } Span;
typedef struct { int line; float level; } Band;
typedef struct { RECT area; int id; } Spot;

static HBRUSH paper;
static wchar_t *body;
static Para *para;
static Span *span;
// A line of lyrics is as tall as its text plus a gap above and below. Rows that it wraps to have no gap.
static int bodyLen,bodyCap,nparas,paraCap,nspans,spanCap,stale=1,rowHeight,textRow,gap,textHeight,scrollY;
static int lyricSize=19,blank=1,following,hasBeat,hot=-1,hotSpot;
static Canvas page;
static Band here={-1,0},sung={-1,0},before={-1,0};
static int sungPart;               // how much of the sounding line has been sung, up to 1000
static Spot spot[64];
static int nspot;
static int wanted,wantedTop;       // a line to bring into view, from 1, and whether it goes near the upper edge
static int opened,seen;            // a new text came in, and the line with the caret was in view
static int keyed=1,lastCaret=-1;   // the caret moves by keys or buttons, not by the mouse
static WNDPROC editorProc;
static ITextDocument *story;
static struct { int from,to,length; } put_={-1,-1,-1};      // the word that was inserted last

static LRESULT ask(UINT msg,WPARAM wp,LPARAM lp){return SendMessageW(field[LYRICS],msg,wp,lp);}
static void refresh(void){InvalidateRect(field[LYRICS],NULL,FALSE);}
static void forget_rows(void){
    for(int i=0;i<nparas;i++)para[i].top=UNKNOWN;
    for(int i=0;i<nspans;i++)span[i].known=0;
    rowHeight=textHeight=0;
}
wchar_t *document(int *length){
    if(stale){
        stale=0;
        int need=GetWindowTextLengthW(field[LYRICS])+2;
        if(need>bodyCap){
            bodyCap=need*2;free(body);
            body=malloc(bodyCap*sizeof(*body));if(!body)abort();
        }
        GETTEXTEX get={.cb=(DWORD)bodyCap*2,.flags=GT_DEFAULT,.codepage=1200};
        bodyLen=(int)ask(EM_GETTEXTEX,(WPARAM)&get,(LPARAM)body);
        body[bodyLen]=0;nparas=nspans=0;
        for(int i=0;i<=bodyLen;i++)if(!i||body[i-1]==13){
            if(nparas==paraCap){
                paraCap=paraCap?paraCap*2:256;
                para=realloc(para,paraCap*sizeof(*para));if(!para)abort();
            }
            para[nparas++]=(Para){.at=i,.kind=LYRIC,.time=-1};
        }
        forget_rows();
    }
    *length=bodyLen;
    return body;
}
static int end_of(int i){return i+1<nparas?para[i+1].at-1:bodyLen;}
static POINTL place_of(int offset){
    POINTL pt={0};POINT at={0};
    ask(EM_POSFROMCHAR,(WPARAM)&pt,offset);
    // While Windows scrolls it already repaints, so ask where the text really is.
    ask(EM_GETSCROLLPOS,0,(LPARAM)&at);
    pt.y+=at.y;
    return pt;
}
static int top_of(int i){
    if(para[i].top==UNKNOWN)para[i].top=place_of(para[i].at).y;
    return para[i].top;
}
static int bottom_of(int i){return i+1<nparas?top_of(i+1):textHeight;}
static int find_para(int offset){
    int lo=0,hi=nparas-1;
    while(lo<hi){int mid=(lo+hi+1)/2;if(para[mid].at<=offset)lo=mid;else hi=mid-1;}
    return lo;
}
static CHARRANGE selection(void){CHARRANGE sel;ask(EM_EXGETSEL,0,(LPARAM)&sel);return sel;}
static int caret_para(void){int n;document(&n);return find_para(selection().cpMin);}
static void read_scroll(void){
    POINT at={0};
    ask(EM_GETSCROLLPOS,0,(LPARAM)&at);
    if(at.y!=scrollY){scrollY=at.y;refresh();}
}
// Where the row with this letter ends.
static int text_end(int n){
    int first=place_of(para[find_para(n)].at).y,y=place_of(n).y;
    return y+textRow+(y==first?2:1)*gap;
}
static void measure_rows(void){
    int n;document(&n);
    if(rowHeight)return;
    int em=px(lyricSize);
    textRow=(em*1265+500)/1000;gap=em*22/100;
    if(nparas>1)gap=max(0,(place_of(para[1].at).y-place_of(0).y-(int)ask(EM_EXLINEFROMCHAR,0,para[1].at)*textRow)/2);
    rowHeight=textRow+2*gap;
    textHeight=text_end(n);
}

// ---- Picture ---------------------------------------------------------------
static DWORD over(DWORD d,DWORD s,unsigned a){
    unsigned b=256-a;
    return (((d&0xff00ff)*b+(s&0xff00ff)*a)>>8&0xff00ff)|(((d&0xff00)*b+(s&0xff00)*a)>>8&0xff00);
}
// Recolour the paper and the letters in a rounded box. Letters are a mix of paper and text,
// so mixing them again from the new colours keeps every edge clean.
static void wash(RECT r,float round,int base,int lit,int ink){
    BYTE lut[3][256];
    for(int k=0;k<3;k++){
        int b=(base>>k*8)&255,t=(BRIGHT>>k*8)&255,now=(lit>>k*8)&255,to=(ink>>k*8)&255;
        for(int v=0;v<256;v++)lut[k][v]=(BYTE)max(0,min(255,now+(v-b)*(to-now)/(t-b)));
    }
    float cx=(r.left+r.right)/2.f,cy=(r.top+r.bottom)/2.f,hw=(r.right-r.left)/2.f,hh=(r.bottom-r.top)/2.f;
    round=min(round,min(hw,hh));
    for(int j=max(0,r.top);j<min(page.h,r.bottom);j++){
        DWORD *row=page.bits+(size_t)j*page.w;
        float qy=fabsf(j+.5f-cy)-(hh-round);
        for(int i=max(0,r.left);i<min(page.w,r.right);i++){
            DWORD c=row[i]&0xffffff;
            if((int)(c>>16)+2<((base>>16)&255))continue;     // the blue of a selection
            DWORD fresh=(DWORD)lut[2][c>>16]<<16|(DWORD)lut[1][(c>>8)&255]<<8|lut[0][c&255];
            float qx=fabsf(i+.5f-cx)-(hw-round);
            if(qx>0&&qy>0){
                float d=sqrtf(qx*qx+qy*qy)-round;
                if(d>=.5f)continue;
                if(d>-.5f)fresh=over(c,fresh,(unsigned)((.5f-d)*256));
            }
            row[i]=fresh;
        }
    }
}
// Windows paints a selection blue. Here it gets a colour of the app. Only colours between
// the blue and the white letters on it are touched.
static void recolour_selection(void){
    CHARRANGE sel=selection();
    if(sel.cpMax<=sel.cpMin)return;
    POINTL a=place_of(sel.cpMin),b=place_of(sel.cpMax);
    DWORD blue=GetSysColor(COLOR_HIGHLIGHT),white=GetSysColor(COLOR_HIGHLIGHTTEXT);
    BYTE lut[3][256];int lo[3],hi[3];
    for(int k=0;k<3;k++){
        int from=(blue>>(16-k*8))&255,to=(white>>(16-k*8))&255,now=(SELECTED>>k*8)&255;
        lo[k]=min(from,to)-6;hi[k]=max(from,to)+6;
        for(int v=0;v<256;v++)lut[k][v]=(BYTE)max(0,min(255,to==from?now:now+(v-from)*(255-now)/(to-from)));
    }
    int next=(int)ask(EM_LINEINDEX,ask(EM_EXLINEFROMCHAR,0,sel.cpMin)+1,0),end=next>0?place_of(next).y:text_end(sel.cpMin);
    int top=max(0,(int)a.y-scrollY),bottom=min(page.h,text_end(sel.cpMax)-scrollY);
    for(int j=top;j<bottom;j++){
        int y=j+scrollY,left=y<end?a.x:0,right=y>=b.y?b.x:page.w;
        DWORD *row=page.bits+(size_t)j*page.w;
        for(int i=max(0,left);i<min(page.w,right);i++){
            int v[3]={(int)(row[i]&255),(int)(row[i]>>8&255),(int)(row[i]>>16&255)};
            if(v[0]>=lo[0]&&v[0]<=hi[0]&&v[1]>=lo[1]&&v[1]<=hi[1]&&v[2]>=lo[2]&&v[2]<=hi[2])
                row[i]=(DWORD)lut[2][v[2]]<<16|(DWORD)lut[1][v[1]]<<8|lut[0][v[0]];
        }
    }
}
static int band_paper(int i){
    int color=PAPER;
    if(i==here.line)color=blend(color,0x3a3d4b,(int)(120*here.level));
    if(i==before.line)color=blend(color,GOLD,(int)(26*before.level));
    if(i==sung.line)color=blend(color,GOLD,(int)(34*sung.level));
    return color;
}
static void find_boxes(Span *s,int line){
    s->known=1;s->box[1]=(RECT){0};
    POINTL a=place_of(s->a),b=place_of(s->b);
    int side=max(2,px(lyricSize)/6),first=top_of(line);
    int y=a.y+(a.y==first?gap:0);
    s->box[0]=(RECT){a.x-side,y,b.x+side,y+textRow};
    if(b.y>a.y){                       // the words continue on the next row
        s->box[0].right=page.w-px(4);
        if(b.x>side)s->box[1]=(RECT){-px(6),b.y,b.x+side,b.y+textRow};
    }
}
static void add_spot(RECT r,int id){if(nspot<64)spot[nspot++]=(Spot){r,id};}
static void draw_heading(int i,RECT all){
    int y=top_of(i)-scrollY,lit=hot==i,color=para[i].color;
    RECT row={0,y,page.w,y+rowHeight};
    draw_shape(&page,all,0,(float)y,(float)page.w,(float)rowHeight,0,PAPER);
    int mid=(row.top+row.bottom)/2+px(1);
    RECT line={px(14),mid-px(14),page.w,mid+px(14)};
    draw_shape(&page,all,0,(float)(mid-px(7)),(float)px(4),(float)px(14),2.f*dpi/96,color);
    draw_label(&page,all,line,14,BOLD,color,0,para[i].name);
    int left=line.left+text_width(page.dc,14,BOLD,para[i].name,(int)wcslen(para[i].name))+px(14),right=page.w-px(4);
    // Buttons from right to left: more, loop, play.
    struct { int icon,width,show; } button[3]={{0xe712,30,lit},{0xe8ee,30,lit&&hasBeat&&para[i].time>=0},{0xf5b0,0,hasBeat&&para[i].time>=0}};
    for(int k=0;k<3;k++){
        if(!button[k].show)continue;
        int id=HEADS+i*4+k,on=hotSpot==id;
        wchar_t clock[24]=L"";
        int wide_=px(button[k].width);
        if(k==2){
            int t=para[i].time;
            swprintf_s(clock,24,L"%d:%02d",t/60000,t/1000%60);
            wide_=text_width(page.dc,12,SEMIBOLD|STEADY,clock,(int)wcslen(clock))+px(34);
        }
        RECT box={right-wide_,mid-px(13),right,mid+px(13)};
        if(on||k==2)draw_shape(&page,all,(float)box.left,(float)box.top,(float)wide_,(float)(box.bottom-box.top),13.f*dpi/96,on?0x343743:0x1f2129);
        RECT face=box;
        if(k==2)face.right=face.left+px(28);
        draw_icon(&page,all,face,k==2?9:13,on?0xffffff:k==2?color:0x9a9eab,button[k].icon);
        if(k==2){RECT label={box.left+px(24),box.top,box.right-px(10),box.bottom};draw_label(&page,all,label,12,SEMIBOLD|STEADY,on?0xffffff:0xb4b8c4,0,clock);}
        add_spot(box,id);
        right=box.left-px(4);
    }
    // Without a time, offer to take the one that sounds now.
    if(hasBeat&&para[i].time<0&&lit){
        const wchar_t *label=L"Đặt giờ";
        int wide_=text_width(page.dc,12,SEMIBOLD,label,7)+px(22),id=HEADS+i*4+3,on=hotSpot==id;
        RECT box={right-wide_,mid-px(13),right,mid+px(13)};
        draw_shape(&page,all,(float)box.left,(float)box.top,(float)wide_,(float)(box.bottom-box.top),13.f*dpi/96,on?0x343743:0x1f2129);
        draw_label(&page,all,box,12,SEMIBOLD,on?0xffffff:0xb4b8c4,1,label);
        add_spot(box,id);right=box.left-px(4);
    }
    if(right-px(8)>left)draw_shape(&page,all,(float)left,(float)mid,(float)(right-px(8)-left),(float)px(1),0,0x282a33);
}
// Let lines dissolve at an edge that hides more text, instead of cutting them.
static void dissolve(int from,int size,int upward){
    for(int j=0;j<size;j++){
        int y=upward?from+j:from-1-j,a=256*(size-j)/(size+1);
        if(y<0||y>=page.h)continue;
        DWORD *p=page.bits+(size_t)y*page.w;
        for(int i=0;i<page.w;i++)p[i]=over(p[i]&0xffffff,PAPER,(unsigned)a);
    }
}
static int fade_above(void){return min(px(18),scrollY);}
static int fade_below(int height){return textHeight?max(0,min(px(26),textHeight-scrollY-height)):0;}
static void paint(HWND w,HDC out,RECT area){
    RECT r;GetClientRect(w,&r);
    if(r.right<=0||r.bottom<=0)return;
    read_scroll();
    canvas_size(&page,r.right,r.bottom);
    FillRect(page.dc,&r,paper);
    CallWindowProcW(editorProc,w,WM_PRINTCLIENT,(WPARAM)page.dc,PRF_CLIENT);
    GdiFlush();
    nspot=0;
    if(rowHeight&&!blank){
        int first=find_para((int)ask(EM_LINEINDEX,ask(EM_GETFIRSTVISIBLELINE,0,0),0)),caret=caret_para();
        CHARRANGE sel=selection();
        for(int i=first;i<nparas;i++){
            int top=top_of(i)-scrollY,bottom=bottom_of(i)-scrollY,base=band_paper(i);
            if(top>=r.bottom)break;
            if(base!=PAPER)wash((RECT){-px(8),top+px(1),r.right+px(8),bottom-px(1)},0,PAPER,base,BRIGHT);
            for(int k=para[i].span;k<para[i].span+para[i].spans;k++){
                if(sel.cpMax>sel.cpMin&&span[k].a<sel.cpMax&&span[k].b>sel.cpMin)continue;
                if(!span[k].known)find_boxes(&span[k],i);
                for(int b=0;b<2;b++)if(span[k].box[b].right>span[k].box[b].left){
                    RECT box=span[k].box[b];OffsetRect(&box,0,-scrollY);
                    int c=span[k].color;
                    wash(box,5.f*dpi/96,base,span[k].strong?blend(base,c,span[k].strong>1?64:44):base,blend(BRIGHT,c,span[k].strong?190:120));
                }
            }
            // What has been sung of this line turns gold, like the words on a karaoke screen.
            if(i==sung.line&&sung.level>0&&sungPart>0&&para[i].kind==LYRIC){
                int rows=max(1,(bottom-top-2*gap)/max(1,textRow)),share=sungPart*rows,end=end_of(i);
                for(int k=0;k<rows;k++){
                    int part=min(1000,share-k*1000),row=top+gap+(k+1)*textRow;
                    if(part<=0)break;
                    int wide_=k==rows-1?(int)place_of(end).x:r.right;
                    draw_shape(&page,r,0,(float)(row-(k<rows-1?px(1):0)),wide_*part/1000.f,(float)px(2),1.f*dpi/96,GOLD);
                }
            }
        }
        recolour_selection();
        for(int i=first;i<nparas;i++){
            if(top_of(i)-scrollY>=r.bottom)break;
            if(para[i].kind==HEADING&&(i!=caret||holder()!=LYRICS))draw_heading(i,r);
        }
    }
    if(blank){
        RECT box=r;box.top=px(lyricSize)*22/100-px(lyricSize)*256/1000;
        draw_label(&page,r,box,lyricSize,REGULAR,0x666a78,4,L"Viết câu đầu tiên ở đây…");
        static const wchar_t *tip[][2]={{L"\xe8d6",L"Vần của dòng trên tự hiện ở cột bên phải, bấm là chèn"},{L"\xe768",L"Tab để phát và dừng beat, kể cả khi đang gõ"},
            {L"\xe710",L"Bấm “Đoạn” ở trên để chia Verse, Hook, Bridge"}};
        for(int i=0;i<3;i++){
            RECT at={0,px(lyricSize)*2+px(16+i*34),px(26),0};at.bottom=at.top+px(28);
            draw_icon(&page,r,at,14,0x8a7434,tip[i][0][0]);
            at.left=px(34);at.right=r.right;draw_label(&page,r,at,14,REGULAR,0x7d8190,0,tip[i][1]);
        }
        GdiFlush();
    }
    if(page.busy){GdiFlush();page.busy=0;}
    dissolve(0,fade_above(),1);
    dissolve(r.bottom,fade_below(r.bottom),0);
    BitBlt(out,area.left,area.top,area.right-area.left,area.bottom-area.top,page.dc,area.left,area.top,SRCCOPY);
}

// ---- The field -------------------------------------------------------------
// Whatever is dropped, only its plain text gets into the lyrics.
static HRESULT STDMETHODCALLTYPE plain_only(void *me,IDataObject *data,CLIPFORMAT *format){
    (void)me;
    FORMATETC text={CF_UNICODETEXT,NULL,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
    *format=CF_UNICODETEXT;
    return IDataObject_QueryGetData(data,&text)==S_OK?S_OK:E_FAIL;
}
static ULONG STDMETHODCALLTYPE alive(void){return 1;}
static HRESULT STDMETHODCALLTYPE unused(void){return E_NOTIMPL;}
static void *filter[]={unused,alive,alive,unused,unused,unused,unused,unused,plain_only,unused,unused,unused,unused};
static void **guard=filter;            // laid out like an IRichEditOleCallback

static int spot_at(int x,int y){
    for(int i=nspot-1;i>=0;i--)if(PtInRect(&spot[i].area,(POINT){x,y}))return spot[i].id;
    return 0;
}
LRESULT page_spot(int id){
    for(int i=0;i<nspot;i++)if(spot[i].id==id){RECT r=spot[i].area;OffsetRect(&r,placed[LYRICS].left,placed[LYRICS].top);return PACK(r);}
    return 0;
}
static void aim(int line,int id){
    if(line==hot&&id==hotSpot)return;
    hot=line;hotSpot=id;refresh();
}
static LRESULT CALLBACK editor(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    static int pressed;
    int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp);
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;HDC out=BeginPaint(w,&ps);
        // Right after a change the app still has to look at the new text. It asks for a picture then.
        if(out&&!stale)paint(w,out,ps.rcPaint);
        EndPaint(w,&ps);return 0;
    }
    case WM_PRINTCLIENT:{RECT r;int n;GetClientRect(w,&r);document(&n);paint(w,(HDC)wp,r);return 0;}
    case WM_MOUSEWHEEL:return SendMessageW(root,msg,wp,lp);
    case WM_MOUSEMOVE:{
        int line=-1;
        if(!(wp&MK_LBUTTON)&&nparas&&rowHeight)for(int i=find_para((int)ask(EM_LINEINDEX,ask(EM_GETFIRSTVISIBLELINE,0,0),0));i<nparas&&top_of(i)-scrollY<=y;i++)
            if(y<bottom_of(i)-scrollY&&para[i].kind==HEADING)line=i;
        aim(line,line<0?0:spot_at(x,y));
        TRACKMOUSEEVENT t={sizeof(t),TME_LEAVE,w,0};TrackMouseEvent(&t);
        if(hotSpot)return 0;
        break;
    }
    case WM_MOUSELEAVE:aim(-1,0);break;
    case WM_SETCURSOR:if(hotSpot){SetCursor(LoadCursorW(NULL,IDC_HAND));return TRUE;}break;
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
        manualUntil=now_ms()+2500;keyed=0;
        pressed=spot_at(x,y);if(pressed)return 0;
        break;
    case WM_LBUTTONUP:if(pressed){int id=pressed;pressed=0;clicked(placed[LYRICS].left+x,placed[LYRICS].top+y);if(id==spot_at(x,y))post(id);return 0;}break;
    case WM_RBUTTONDOWN:{
        // A right click outside the selection moves the caret there first, as everywhere else.
        SetFocus(w);
        POINTL at={x,y};int n;document(&n);
        int c=(int)ask(EM_CHARFROMPOS,0,(LPARAM)&at);CHARRANGE sel=selection();
        if(c<sel.cpMin||c>=sel.cpMax)ask(EM_SETSEL,c,c);
        return 0;
    }
    case WM_RBUTTONUP:clicked(placed[LYRICS].left+x,placed[LYRICS].top+y);post(PAGE_MENU);return 0;
    case WM_KEYDOWN:case WM_CHAR:keyed=1;
    case WM_VSCROLL:case WM_IME_STARTCOMPOSITION:manualUntil=now_ms()+2500;break;
    case WM_PASTE:paste_clean(w);return 0;
    }
    return CallWindowProcW(editorProc,w,msg,wp,lp);
}
int page_start(void){
    HWND w=field[LYRICS];
    paper=CreateSolidBrush(rgb(PAPER));
    editorProc=(WNDPROC)SetWindowLongPtrW(w,GWLP_WNDPROC,(LONG_PTR)editor);
    ask(EM_EXLIMITTEXT,0,1000000);
    ask(EM_SETOLECALLBACK,0,(LPARAM)&guard);
    ask(EM_SETBKGNDCOLOR,0,rgb(PAPER));
    ask(EM_SETEVENTMASK,0,ENM_CHANGE|ENM_SELCHANGE|ENM_SCROLL);
    ask(EM_SETUNDOLIMIT,500,0);
    static const GUID text={0x8cc497c0,0xa1df,0x11ce,{0x80,0x98,0,0xaa,0,0x47,0xbe,0x5d}};
    IUnknown *ole=NULL;
    if(ask(EM_GETOLEINTERFACE,0,(LPARAM)&ole)&&ole){IUnknown_QueryInterface(ole,&text,(void**)&story);IUnknown_Release(ole);}
    return 1;
}
static void set_spacing(void){
    int around=MulDiv(px(lyricSize)*22/100,1440,max(48,(int)GetDpiForWindow(field[LYRICS])));
    PARAFORMAT2 pf={.cbSize=sizeof(pf),.dwMask=PFM_LINESPACING|PFM_SPACEBEFORE|PFM_SPACEAFTER,.bLineSpacingRule=5,.dyLineSpacing=20,.dySpaceBefore=around,.dySpaceAfter=around};
    CHARRANGE sel=selection();
    ask(EM_SETSEL,0,-1);ask(EM_SETPARAFORMAT,0,(LPARAM)&pf);
    ask(EM_EXSETSEL,0,(LPARAM)&sel);
}
// A new font also resets the colour and the spacing. This changes how the text looks, not what it says.
void page_dress(void){
    int was=setting;
    POINT at;ask(EM_GETSCROLLPOS,0,(LPARAM)&at);
    int first=nparas&&rowHeight?at.y*100/rowHeight:0;
    setting=1;
    if(story)ITextDocument_Undo(story,tomSuspend,NULL);    // Ctrl+Z is for the words
    ask(WM_SETREDRAW,FALSE,0);
    ask(WM_SETFONT,(WPARAM)font(lyricSize,REGULAR),TRUE);
    CHARFORMAT2W cf={.cbSize=sizeof(cf),.dwMask=CFM_COLOR,.crTextColor=rgb(BRIGHT)};
    ask(EM_SETCHARFORMAT,SCF_ALL,(LPARAM)&cf);
    set_spacing();
    ask(WM_SETREDRAW,TRUE,0);
    if(story)ITextDocument_Undo(story,tomResume,NULL);
    setting=was;
    int n;document(&n);
    forget_rows();measure_rows();
    at.y=first*rowHeight/100;ask(EM_SETSCROLLPOS,0,(LPARAM)&at);
    if(seen&&!wanted){wanted=caret_para()+1;wantedTop=0;}
    refresh();post(FRAME);
}
void page_changed(void){
    stale=1;
    int none=!GetWindowTextLengthW(field[LYRICS]);
    if(none!=blank){blank=none;refresh();}
}
void page_resized(int wider){if(wider)forget_rows();refresh();}
void page_reset(int empty){
    set_spacing();ask(EM_EMPTYUNDOBUFFER,0,0);
    stale=opened=1;blank=empty;sung=before=here=(Band){-1,0};put_.length=-1;
}
int win_size(int size){
    if(size>=14&&size<=34&&size!=lyricSize){lyricSize=size;page_dress();}
    return lyricSize;
}
// One line per paragraph: kind number syllables colour letter time, then ";from to colour strength"
// for every coloured group of words, and "|name" for a heading.
void win_marks(Bytes p,size_t n){
    int length;document(&length);
    char *text=malloc(n+1),*s=text;if(!text)abort();
    memcpy(text,p,n);text[n]=0;nspans=0;
    for(int i=0;i<nparas;i++){
        Para *q=&para[i];
        q->span=nspans;q->spans=0;q->name[0]=0;q->kind=LYRIC;q->num=q->count=q->letter=0;q->time=-1;
        if(!*s)continue;
        q->kind=strtol(s,&s,10);q->num=strtol(s,&s,10);q->count=strtol(s,&s,10);
        q->color=strtol(s,&s,10);q->letter=strtol(s,&s,10);q->time=strtol(s,&s,10);
        while(*s==';'){
            if(nspans==spanCap){spanCap=spanCap?spanCap*2:256;span=realloc(span,spanCap*sizeof(*span));if(!span)abort();}
            Span *k=&span[nspans++];
            k->a=q->at+strtol(s+1,&s,10);k->b=q->at+strtol(s,&s,10);k->color=strtol(s,&s,10);k->strong=strtol(s,&s,10);k->known=0;
            int end=end_of(i);k->a=min(k->a,end);k->b=min(k->b,end);q->spans++;
        }
        char *next=strchr(s,'\n');
        if(*s=='|'){
            int len=(int)(next?next-s-1:strlen(s+1));
            q->name[max(0,MultiByteToWideChar(CP_UTF8,0,s+1,min(len,110),q->name,39))]=0;
        }
        s=next?next+1:s+strlen(s);
    }
    free(text);
    refresh();
}
// The line that sounds now, or -1, and how much of it has been sung.
void win_sing(int line,int part){
    if(line!=sung.line){before=sung;sung=(Band){line,0};refresh();}
    if(part!=sungPart){sungPart=part;if(line>=0)refresh();}
}
static void step_band(Band *b,float goal){
    if(b->level==goal)return;
    b->level=(float)(b->level<goal?min(goal,b->level+step/140):max(goal,b->level-step/200));
    if(b->level!=goal)animate();
    refresh();
}
void win_place(int i,int x,int y,int w,int h);
// The page around the text field: line numbers, syllable counts, rhyme letters and scrolling.
// While the sidebar slides, the field only moves. slack is the width it does not have yet.
void win_page(int x,int y,int w,int h,int slack,int beat,int follow){
    HWND text=field[LYRICS];
    Pane *p=&pane[VERSES];
    int n=0;
    win_place(LYRICS,x+GUTTER,y,w-GUTTER-MARGIN-slack,h);
    document(&n);
    read_scroll();measure_rows();
    // A field that was hidden wraps its lines some time after it got its width.
    int again=text_end(n)!=textHeight;
    if(again){forget_rows();measure_rows();refresh();}
    if(beat!=hasBeat){hasBeat=beat;refresh();}
    p->view=(RECT){px(x),px(y),px(x+w),px(y+h)};
    p->content=textHeight;
    static int lastSung=-1,tall,broad;
    int changed=sung.line!=lastSung,high=px(h),broad_=px(w-slack);
    int at_=selection().cpMin,caret=find_para(at_),held=holder()==LYRICS;
    lastSung=sung.line;
    // Another size wraps the lines anew. What is being written stays in view.
    if((again||high!=tall||broad_!=broad)&&seen&&!wanted&&!(follow&&sung.line>=0)){wanted=caret+1;wantedTop=0;}
    tall=high;broad=broad_;
    if(wanted){
        int i=min(wanted,nparas)-1,top=top_of(i),bottom=bottom_of(i);
        p->at=p->goal=scrollY;
        if(wantedTop||top<scrollY+rowHeight)p->goal=top-rowHeight/2;
        else if(bottom>scrollY+high-rowHeight)p->goal=opened?top-high*6/10:bottom+rowHeight-high;
        wanted=0;
    }else if(follow&&sung.line>=0&&sung.line<nparas&&(changed||!following)&&now_ms()>manualUntil&&GetCapture()!=text){
        int top=top_of(sung.line)-scrollY;
        if(top<rowHeight||top>high*6/10)p->goal=max(0,min(limit_of(p),top_of(sung.line)-high/3));
    }else if(keyed&&at_!=lastCaret){
        // One more row stays in view above and below the one that is being written.
        int y_=place_of(at_).y;
        p->at=p->goal=scrollY;
        if(y_-rowHeight<scrollY)p->goal=y_-rowHeight;
        else if(y_+2*rowHeight>scrollY+high)p->goal=y_+2*rowHeight-high;
    }else if(scrollY!=lround(p->at))p->at=p->goal=scrollY;     // Windows moved the text
    lastCaret=at_;
    following=follow;
    p->goal=max(0,min(limit_of(p),p->goal));
    if(p->at!=p->goal){
        p->at=opened?p->goal:toward(scrollY==lround(p->at)?p->at:scrollY,p->goal);
        POINT to={0,(LONG)lround(p->at)};
        ask(EM_SETSCROLLPOS,0,(LPARAM)&to);
        read_scroll();
        if(scrollY!=to.y)p->at=p->goal=scrollY;else animate();
    }
    opened=0;seen=!blank&&top_of(caret)-p->goal<high&&bottom_of(caret)>p->goal;
    if(caret!=here.line){here=(Band){caret,.5f};refresh();}
    step_band(&here,blank||!held?0:1);step_band(&sung,sung.line>=0);step_band(&before,0);
    RECT view={px(x),px(y),px(x+w),px(y+h)};
    frame_view(&view,0);
    int first=find_para((int)ask(EM_LINEINDEX,ask(EM_GETFIRSTVISIBLELINE,0,0),0)),em=px(lyricSize);
    for(int i=first;i<nparas&&!blank;i++){
        Para *q=&para[i];
        int at=px(y)+top_of(i)-scrollY,end=px(y)+bottom_of(i)-scrollY;
        if(at>=view.bottom)break;
        if(q->kind!=LYRIC)continue;
        int mid=at+gap+em*67/100,id=LINES+i,over_=hovered()==id;
        int base=band_paper(i);
        // Bands reach from edge to edge, so that a line and its numbers read as one.
        if(base!=PAPER)frame_shape((float)px(x+4),(float)(at+px(1)),(float)(px(x+w-4)-px(x+4)),(float)(end-at-px(2)),7.f*dpi/96,base);
        RECT num={px(x),mid-px(12),px(x+GUTTER-16),mid+px(12)},cell={px(x+8),at,px(x+GUTTER-6),end};
        if(over_&&beat){
            RECT face={px(x+GUTTER-40),mid-px(12),px(x+GUTTER-12),mid+px(12)};
            char icon[4]={0};WideCharToMultiByte(CP_UTF8,0,q->time>=0?L"\xf5b0":L"\xe916",1,icon,4,NULL,NULL);
            frame_text(face,q->time>=0?11:14,ICONS,GOLD,1,(Bytes)icon,3);
        }else{
            char s[16];int len=snprintf(s,sizeof(s),"%d",q->num);
            frame_text(num,12,MEDIUM|STEADY,i==sung.line?GOLD:i==caret&&held?0xd6d8e0:q->time>=0&&beat?0x9a8a55:0x555966,2,(Bytes)s,len);
        }
        if(beat){add_hit(cell,id);add_tip(q->time>=0?L"Phát từ dòng này":L"Cho dòng này bắt đầu ở chỗ đang nghe\tCtrl + T");}
        if(q->count){
            char s[16];int len=snprintf(s,sizeof(s),"%d",q->count);
            frame_text((RECT){px(x+w-MARGIN+4),mid-px(12),px(x+w-40),mid+px(12)},12,MEDIUM|STEADY,i==caret&&held?0xd6d8e0:0x555966,2,(Bytes)s,len);
        }
        if(q->letter){
            char s[2]={(char)('A'+(q->letter-1)%26),0};
            RECT box={px(x+w-32),mid-px(9),px(x+w-14),mid+px(9)};
            frame_shape((float)box.left,(float)box.top,(float)(box.right-box.left),(float)(box.bottom-box.top),5.f*dpi/96,blend(base,q->color,44));
            frame_text(box,11,BOLD,q->color,1,(Bytes)s,1);
        }
    }
    frame_view(NULL,0);
    RECT edge={px(x),px(y),px(x+w-12),px(y)+fade_above()};
    frame_shade(edge,PAPER,1);
    edge.bottom=px(y+h);edge.top=edge.bottom-fade_below(high);
    frame_shade(edge,PAPER,0);
    draw_thumb(VERSES);
    UpdateWindow(text);
}

// ---- Editing ---------------------------------------------------------------
void clean_text(wchar_t *s){
    // One kind of line break, no tabs, no invisible characters that web pages like to add.
    wchar_t *to=s;
    for(wchar_t *p=s;*p;p++){
        if(*p==13){if(p[1]==10)p++;*to++=10;}
        else if(*p==0x2028||*p==0x2029)*to++=10;
        else if(*p==9||*p==0xa0)*to++=L' ';
        else if(*p==0x200b||*p==0xfeff||*p==0x200e||*p==0xad||(*p<32&&*p!=10))continue;
        else *to++=*p;
    }
    *to=0;
}
void paste_clean(HWND w){
    wchar_t *text=clip_text();
    if(!text)return;
    int n=(int)wcslen(text),room=n*2+16;
    wchar_t *s=calloc((size_t)room,sizeof(*s));if(!s)abort();
    // An accent stored apart from its vowel would lead to the wrong rhymes.
    if(n&&!FoldStringW(MAP_PRECOMPOSED,text,n,s,room-1))wcscpy_s(s,(size_t)room,text);
    clean_text(s);
    SendMessageW(w,EM_REPLACESEL,TRUE,(LPARAM)s);
    free(s);free(text);
}
int win_line(int go){
    int n=0;document(&n);
    if(go<=0)return find_para(selection().cpMin)+1;
    int i=min(go,nparas)-1;
    ask(EM_SETSEL,end_of(i),end_of(i));
    keyed=1;lastCaret=-1;
    return i+1;
}
// Select what stands between the brackets of a heading.
void win_select_name(int line){
    int n;wchar_t *s=document(&n);
    if(line<1||line>nparas)return;
    int a=para[line-1].at,b=end_of(line-1);
    if(b-a>1&&s[a]==L'['&&s[b-1]==L']'){a++;b--;}
    ask(EM_SETSEL,a,b);
}
// Bring a line into view with the next frame: just so, or to the upper edge.
void win_show_line(int line,int top){
    wanted=max(1,line);wantedTop=top;
    manualUntil=now_ms()+1200;animate();
}
// Replace count lines from first on, counted from 0. An empty text removes them. One undo step.
void win_rewrite(int first,int count,Bytes p,size_t n){
    int length;document(&length);
    first=max(0,min(first,nparas));count=max(0,min(count,nparas-first));
    wchar_t *text=wide(p,n),*s=calloc(n+3,sizeof(*s));if(!s)abort();
    int a=first<nparas?para[first].at:length,b=count?end_of(first+count-1):a;
    if(!count)swprintf_s(s,n+3,first<nparas?L"%ls\n":L"\n%ls",text);
    else if(n)wcscpy_s(s,n+3,text);
    else if(first+count<nparas)b++;       // take a line break along
    else if(a)a--;
    CHARRANGE sel={a,b};
    ask(EM_EXSETSEL,0,(LPARAM)&sel);
    ask(EM_REPLACESEL,TRUE,(LPARAM)s);
    put_.length=-1;page_changed();
    free(text);free(s);
}
static int same_word(const wchar_t *a,const wchar_t *b,int n){return CompareStringOrdinal(a,n,b,n,TRUE)==CSTR_EQUAL;}
// Insert a rhyme at the caret. Another one right after it takes its place, so words can be tried
// one after the other. Words that already stand before the caret are not written twice.
void win_insert(Bytes p,size_t n){
    CHARRANGE sel=selection();
    int length=0;wchar_t *s=document(&length),*word=wide(p,n);
    if(put_.length==length&&sel.cpMin==sel.cpMax&&sel.cpMin==put_.to)sel.cpMin=put_.from;
    int a=max(0,min(sel.cpMin,length)),b=max(a,min(sel.cpMax,length)),len=(int)wcslen(word),skip=0;
    int end=a;while(end>0&&s[end-1]==L' ')end--;
    if(a==b)for(int k=len-1;k>0;k--)if(word[k]==L' '&&k<=end&&same_word(s+end-k,word,k)&&(end==k||iswspace(s[end-k-1]))){skip=k+1;break;}
    wchar_t *out=calloc((size_t)len+4,sizeof(*out));if(!out)abort();
    if(a&&!iswspace(s[a-1])&&!wcschr(L"([“",s[a-1]))wcscat_s(out,(size_t)len+4,L" ");
    wcscat_s(out,(size_t)len+4,word+skip);
    // The first word of a line starts with a capital, like the lines around it.
    if(!a||s[a-1]==13)CharUpperBuffW(out,1);
    if(b<length&&!iswspace(s[b])&&!wcschr(L",.!?…;:)]”",s[b]))wcscat_s(out,(size_t)len+4,L" ");
    int added=(int)wcslen(out);
    ask(EM_EXSETSEL,0,(LPARAM)&(CHARRANGE){a,b});
    ask(EM_REPLACESEL,TRUE,(LPARAM)out);
    page_changed();document(&length);
    put_.from=a;put_.to=a+added;put_.length=length;keyed=1;
    free(out);free(word);
}
// 0 undo, 1 redo, 2 cut, 3 copy, 4 paste, 5 select everything.
void win_edit(int what){
    if(what==4)paste_clean(field[LYRICS]);
    else if(what==5)ask(EM_SETSEL,0,-1);
    else ask(what==0?EM_UNDO:what==1?EM_REDO:what==2?WM_CUT:WM_COPY,0,0);
}
// The selected words, or the word under the caret.
int page_words(int whole,wchar_t *out,int room){
    int n;wchar_t *s=document(&n);
    CHARRANGE sel=selection();
    int a=max(0,min(sel.cpMin,n)),b=max(a,min(sel.cpMax,n));
    if(a==b&&whole){
        while(a>0&&!iswspace(s[a-1])&&!wcschr(L",.!?…;:()[]“”\"",s[a-1]))a--;
        while(b<n&&!iswspace(s[b])&&!wcschr(L",.!?…;:()[]“”\"",s[b]))b++;
    }
    int len=min(room-1,b-a);
    wmemcpy(out,s+a,len);out[len]=0;
    return len;
}
