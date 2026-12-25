// Software renderer. The app describes the whole window every frame. Each
// command is hashed into the tiles it touches, and only tiles whose hash has
// changed are repainted and copied to the screen.
#include "van.h"
#include <math.h>
#include <emmintrin.h>
#define TILE 32

enum { SHAPE, HALO, LABEL, ICON, SHADE, VEIL };
typedef struct {
    RECT area;                    // touched pixels, already clipped
    RECT box;
    float x,y,w,h,r;
    int kind,color,other,size,style,align;
    unsigned at,len;
} Op;
typedef struct { int code,size,w,h,x,y; BYTE *mask; } Glyph;
typedef struct { uint64_t key; int w,h,plain; } Extent;

int dpi=96;
static HFONT fonts[STYLES][100];
static Glyph glyphs[96];
static int nglyph;
static Extent extents[1024];       // how much room a text needs, by hash
static Canvas screen;
static Op *ops;
static int nops,opcap;
static unsigned char *text;
static unsigned textlen,textcap;
static uint64_t *fresh,*shown;
static int cols,rows;
static RECT clip;                  // what the current scroll view shows
static int shift;                  // how far its content has moved, in pixels

int px(int n){return MulDiv(n,dpi,96);}
int dp(int n){return MulDiv(n,96,dpi);}
COLORREF rgb(int v){return RGB((v>>16)&255,(v>>8)&255,v&255);}
int blend(int a,int b,int t){
    int out=0;
    for(int shift=16;shift>=0;shift-=8){
        int x=(a>>shift)&255,y=(b>>shift)&255;
        out|=(x+(y-x)*t/255)<<shift;
    }
    return out;
}
wchar_t *wide(Bytes p,size_t n){
    wchar_t *s=calloc(n+1,sizeof(wchar_t));
    if(!s)abort();
    if(n)MultiByteToWideChar(CP_UTF8,0,(const char*)p,(int)n,s,(int)n);
    return s;
}
static const struct { const wchar_t *face; int weight,italic; } faces[STYLES]={
    [REGULAR]={L"Be Vietnam Pro",400,0},[SEMIBOLD]={L"Be Vietnam Pro SemiBold",600,0},
    [LOGO]={L"Be Vietnam Pro Black",900,1},[ICONS]={L"Segoe MDL2 Assets",400,0},
    [MEDIUM]={L"Be Vietnam Pro Medium",500,0},[BOLD]={L"Be Vietnam Pro",700,0}};
HFONT font(int size,int style){
    style&=7;
    if(style>=STYLES||size<1||size>99)abort();
    // ClearType smooths sideways only, which leaves steps in the curves of large text.
    if(!fonts[style][size])fonts[style][size]=CreateFontW(-px(size),0,0,0,faces[style].weight,faces[style].italic,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,size<20?CLEARTYPE_QUALITY:ANTIALIASED_QUALITY,DEFAULT_PITCH,faces[style].face);
    return fonts[style][size];
}
void forget_fonts(void){
    for(int i=0;i<STYLES;i++)for(int j=1;j<100;j++)if(fonts[i][j]){DeleteObject(fonts[i][j]);fonts[i][j]=NULL;}
    while(nglyph)free(glyphs[--nglyph].mask);
    memset(extents,0,sizeof(extents));
}
// The font leaves room above the letters for stacked accents. Without this, labels sit too low.
static int lift(int size,int style){return (style&7)==ICONS?0:(px(size)*13+50)/100;}
// How far apart the letters of a STEADY or SPACED text stand. The font has to be selected.
// Returns the whole width. *lead is where the first letter starts.
static int space_out(HDC dc,int style,const wchar_t *s,int n,int *dx,int *lead){
    int total=0,room=0,digit[10];
    *lead=0;
    if(style&STEADY&&GetCharWidth32W(dc,L'0',L'9',digit))for(int i=0;i<10;i++)room=max(room,digit[i]);
    for(int i=0;i<n;i++){
        SIZE z={0};GetTextExtentPoint32W(dc,s+i,1,&z);
        dx[i]=z.cx+(style&SPACED?px(1):0);
        if(!room||s[i]<L'0'||s[i]>L'9')continue;
        int half=(room-z.cx)/2;
        if(i)dx[i-1]+=half;else *lead=half;
        dx[i]+=room-z.cx-half;
    }
    for(int i=0;i<n;i++)total+=dx[i];
    return total+*lead;
}
static uint64_t mix(uint64_t h,uint64_t v){h=(h^v)*0x9E3779B97F4A7C15ull;return h^(h>>29);}
static Extent *extent(HDC dc,int size,int style,const wchar_t *s,int n){
    uint64_t key=mix(size*64+style+1,n);
    for(int i=0;i<n;i+=4){uint64_t v=0;memcpy(&v,s+i,min(4,n-i)*sizeof(*s));key=mix(key,v);}
    Extent *e=&extents[key&1023];
    SelectObject(dc,font(size,style));
    if(e->key!=key){
        SIZE t={0};RECT r={0};
        GetTextExtentPoint32W(dc,s,n,&t);
        if(style&(STEADY|SPACED)&&n<256){int dx[256],lead;*e=(Extent){key,space_out(dc,style,s,n,dx,&lead),t.cy,1};return e;}
        DrawTextW(dc,s,n,&r,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX);
        *e=(Extent){key,t.cx,t.cy,r.right==t.cx};     // DrawText moves pairs like AV closer together
    }
    return e;
}
int text_width(HDC dc,int size,int style,const wchar_t *s,int n){return extent(dc,size,style,s,n)->w;}
static RECT meet(RECT a,RECT b){
    RECT r={max(a.left,b.left),max(a.top,b.top),min(a.right,b.right),min(a.bottom,b.bottom)};
    return r;
}
static int empty(RECT r){return r.right<=r.left||r.bottom<=r.top;}

int canvas_size(Canvas *c,int w,int h){
    if(c->map&&c->w==w&&c->h==h)return 0;
    if(!c->dc)c->dc=CreateCompatibleDC(NULL);
    BITMAPINFO info={.bmiHeader={.biSize=sizeof(BITMAPINFOHEADER),.biWidth=w,
        .biHeight=-h,.biPlanes=1,.biBitCount=32,.biCompression=BI_RGB}};
    DWORD *bits=NULL;
    HBITMAP map=CreateDIBSection(NULL,&info,DIB_RGB_COLORS,(void**)&bits,NULL,0);
    if(!map)abort();
    HGDIOBJ old=SelectObject(c->dc,map);
    if(c->map)DeleteObject(c->map);else c->old=old;
    c->map=map;c->bits=bits;c->w=w;c->h=h;c->busy=0;
    SetBkMode(c->dc,TRANSPARENT);
    return 1;
}
void canvas_free(Canvas *c){
    if(c->map){SelectObject(c->dc,c->old);DeleteObject(c->map);}
    if(c->dc)DeleteDC(c->dc);
    *c=(Canvas){0};
}
// GDI queues text. Finish it before touching the same pixels directly.
static void settle(Canvas *c){if(c->busy){GdiFlush();c->busy=0;}}
static DWORD over(DWORD d,DWORD s,unsigned a){
    unsigned b=256-a;
    return (((d&0xff00ff)*b+(s&0xff00ff)*a)>>8&0xff00ff)|(((d&0xff00)*b+(s&0xff00)*a)>>8&0xff00);
}
static unsigned cover(float d){return d<=-.5f?256:d>=.5f?0:(unsigned)((.5f-d)*256);}
// Soft colour changes need fewer steps than the eye can see. An ordered pattern
// spreads the rounding error over 8 by 8 pixels, so no bands appear.
static const BYTE grain[8][8]={{0,32,8,40,2,34,10,42},{48,16,56,24,50,18,58,26},{12,44,4,36,14,46,6,38},{60,28,52,20,62,30,54,22},
    {3,35,11,43,1,33,9,41},{51,19,59,27,49,17,57,25},{15,47,7,39,13,45,5,37},{63,31,55,23,61,29,53,21}};
// amount runs from 0 to 256.
static DWORD between(int from,int to,int amount,int noise){
    DWORD out=0;
    for(int s=0;s<24;s+=8){
        int a=(from>>s)&255,b=(to>>s)&255;
        out|=(DWORD)((a*256+(b-a)*amount+noise*4+2)>>8)<<s;
    }
    return out;
}
static int part(float t){return (int)(256*min(1,max(0,t))+.5f);}
// The same for four pixels at once. dots holds the pattern for two neighbours from any column on.
static __m128i dots[8][8];
static __m128i colours(DWORD c){return _mm_unpacklo_epi8(_mm_set1_epi32((int)c),_mm_setzero_si128());}
static __m128i towards(__m128i from,__m128i to,__m128i amount,int x,int y){
    const __m128i *dot=dots[y&7],none=_mm_setzero_si128();
    amount=_mm_packs_epi32(amount,amount);
    amount=_mm_unpacklo_epi16(amount,amount);
    __m128i a=_mm_unpacklo_epi8(from,none),b=_mm_unpackhi_epi8(from,none);
    a=_mm_add_epi16(_mm_slli_epi16(a,8),_mm_mullo_epi16(_mm_sub_epi16(to,a),_mm_unpacklo_epi32(amount,amount)));
    b=_mm_add_epi16(_mm_slli_epi16(b,8),_mm_mullo_epi16(_mm_sub_epi16(to,b),_mm_unpackhi_epi32(amount,amount)));
    a=_mm_srli_epi16(_mm_add_epi16(a,dot[x&7]),8);
    b=_mm_srli_epi16(_mm_add_epi16(b,dot[(x+2)&7]),8);
    return _mm_packus_epi16(a,b);
}
static void prepare_dots(void){
    for(int j=0;j<8;j++)for(int i=0;i<8;i++){
        short a=(short)(grain[j][i]*4+2),b=(short)(grain[j][(i+1)&7]*4+2);
        dots[j][i]=_mm_set_epi16(b,b,b,b,a,a,a,a);
    }
}
// Eight colours repeat along a row. Copying what is already there doubles it each time.
static void repeat(DWORD *row,int n,const DWORD *tone,int phase){
    int done=min(8,n);
    for(int i=0;i<done;i++)row[i]=tone[(phase+i)&7];
    while(done<n){
        int more=min(done,n-done);
        memcpy(row+done,row,(size_t)more*sizeof(*row));done+=more;
    }
}
// Rounded rectangle at any sub-pixel position. Coverage comes from the
// distance to the outline, so curves and moving edges stay smooth.
// The colour may change from top to bottom, or across from left to right.
// With a rim only that many pixels along the outline matter: something else covers the rest.
static void draw_fill(Canvas *c,RECT area,float x,float y,float w,float h,float r,int color,int other,int across,int rim){
    settle(c);
    float hw=w/2,hh=h/2,cx=x+hw,cy=y+hh;
    r=min(r,min(hw,hh));
    int left=(int)ceilf(x+max(r,1.f)),right=(int)floorf(x+w-max(r,1.f)),flat=color==other;
    left=max(area.left,min(area.right,left));right=max(left,min(area.right,right));
    if(!flat&&!_mm_cvtsi128_si32(dots[0][0]))prepare_dots();
    __m128i from=_mm_set1_epi32(color),to=colours((DWORD)other);
    DWORD tone[8];
    for(int k=0;k<8;k++)tone[k]=(DWORD)color;
    for(int j=area.top;j<area.bottom;j++){
        float fy=fabsf(j+.5f-cy),qy=fy-(hh-r);
        unsigned mid=cover(fy-hh);
        if(!mid)continue;
        DWORD *row=c->bits+(size_t)j*c->w;
        if(!flat&&!across){
            __m128i amount=_mm_set1_epi32(part((j+.5f-y)/h));
            _mm_storeu_si128((__m128i*)tone,towards(from,to,amount,0,j));
            _mm_storeu_si128((__m128i*)(tone+4),towards(from,to,amount,4,j));
        }
#define TONE(i) (across?between(color,other,part((i+.5f-x)/w),grain[j&7][(i)&7]):tone[(i)&7])
        for(int i=area.left;i<area.right;i++){
            if(i==left&&right>left){
                if(rim&&fy<hh-rim)i=right;
                else if(mid<256)for(;i<right;i++)row[i]=over(row[i],TONE(i),mid);
                else if(across){
                    for(;i+4<=right;i+=4){
                        __m128 t=_mm_mul_ps(_mm_add_ps(_mm_set1_ps(i+.5f-x),_mm_setr_ps(0,1,2,3)),_mm_set1_ps(256/w));
                        _mm_storeu_si128((__m128i*)(row+i),towards(from,to,_mm_cvttps_epi32(_mm_add_ps(t,_mm_set1_ps(.5f))),i,j));
                    }
                    for(;i<right;i++)row[i]=TONE(i);
                }else{repeat(row+i,right-i,tone,i);i=right;}
                if(i==area.right)break;
            }
            float qx=fabsf(i+.5f-cx)-(hw-r);
            unsigned a=cover((qx>0&&qy>0?sqrtf(qx*qx+qy*qy):max(qx,qy))-r);
            if(a)row[i]=a==256?TONE(i):over(row[i],TONE(i),a);
        }
#undef TONE
    }
}
// A see-through rounded rectangle. alpha runs up to 255.
void draw_veil(Canvas *c,RECT area,float x,float y,float w,float h,float r,int color,int alpha){
    settle(c);
    float hw=w/2,hh=h/2,cx=x+hw,cy=y+hh;
    r=min(r,min(hw,hh));
    for(int j=area.top;j<area.bottom;j++){
        float qy=fabsf(j+.5f-cy)-(hh-r);
        DWORD *row=c->bits+(size_t)j*c->w;
        for(int i=area.left;i<area.right;i++){
            float qx=fabsf(i+.5f-cx)-(hw-r);
            unsigned a=cover((qx>0&&qy>0?sqrtf(qx*qx+qy*qy):max(qx,qy))-r)*(unsigned)alpha/255;
            if(a)row[i]=over(row[i],(DWORD)color,a);
        }
    }
}
void draw_shape(Canvas *c,RECT area,float x,float y,float w,float h,float r,int color){draw_fill(c,area,x,y,w,h,r,color,color,0,0);}
void draw_grade(Canvas *c,RECT area,float x,float y,float w,float h,float r,int color,int other){draw_fill(c,area,x,y,w,h,r,color,other,0,0);}
// Light around a rounded rectangle, or its shadow, which falls a few pixels lower.
// It fades out over soft pixels. The rectangle is painted later and hides what is under it.
static void draw_halo(Canvas *c,RECT area,float x,float y,float w,float h,float r,int soft,int drop,int color,int strength){
    settle(c);
    if(!_mm_cvtsi128_si32(dots[0][0]))prepare_dots();
    float hw=w/2,hh=h/2,cx=x+hw,cy=y+hh+drop;
    r=min(r,min(hw,hh));
    __m128i to=colours((DWORD)color);
    __m128 none=_mm_setzero_ps(),sign=_mm_set1_ps(-0.f),one=_mm_set1_ps(1),half=_mm_set1_ps(.5f);
    __m128 in=_mm_set1_ps(hw-r),turn=_mm_set1_ps(r),fade=_mm_set1_ps(-1.f/soft),full=_mm_set1_ps(256*strength/255.f);
    for(int j=area.top;j<area.bottom;j++){
        float q=fabsf(j+.5f-cy)-(hh-r);
        if(q-r>=soft)continue;
        float bend=j<y+1||j>=y+h-1?hw:j<y+r||j>=y+h-r?r:1;      // hidden from here to the other side
        int from=max(area.left,(int)ceilf(x+bend)),back=max(from,(int)floorf(x+w-bend));
        __m128 qy=_mm_set1_ps(q),up=_mm_max_ps(qy,none),up2=_mm_mul_ps(up,up);
        DWORD *row=c->bits+(size_t)j*c->w;
        for(int side=0;side<2;side++){
            int end=side?area.right:min(area.right,from);
            for(int i=side?back:area.left;i<end;i+=4){
                __m128 at=_mm_add_ps(_mm_set1_ps(i+.5f-cx),_mm_setr_ps(0,1,2,3));
                __m128 qx=_mm_sub_ps(_mm_andnot_ps(sign,at),in),out=_mm_max_ps(qx,none);
                __m128 d=_mm_sub_ps(_mm_add_ps(_mm_sqrt_ps(_mm_add_ps(_mm_mul_ps(out,out),up2)),_mm_min_ps(_mm_max_ps(qx,qy),none)),turn);
                __m128 t=_mm_max_ps(none,_mm_min_ps(one,_mm_add_ps(one,_mm_mul_ps(d,fade))));
                __m128i amount=_mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(_mm_mul_ps(t,t),full),half));
                if(!_mm_movemask_epi8(_mm_cmpgt_epi32(amount,_mm_setzero_si128())))continue;
                if(end-i>=4)_mm_storeu_si128((__m128i*)(row+i),towards(_mm_loadu_si128((__m128i*)(row+i)),to,amount,i,j));
                else{
                    DWORD few[4]={0};
                    memcpy(few,row+i,(size_t)(end-i)*sizeof(*few));
                    _mm_storeu_si128((__m128i*)few,towards(_mm_loadu_si128((__m128i*)few),to,amount,i,j));
                    memcpy(row+i,few,(size_t)(end-i)*sizeof(*few));
                }
            }
        }
    }
}
static Glyph *glyph(Canvas *c,int code,int size){
    for(int i=0;i<nglyph;i++)if(glyphs[i].code==code&&glyphs[i].size==size)return &glyphs[i];
    if(nglyph==96)while(nglyph)free(glyphs[--nglyph].mask);
    static const MAT2 same={{0,1},{0,0},{0,0},{0,1}};
    GLYPHMETRICS m={0};TEXTMETRICW tm;
    SelectObject(c->dc,font(size,ICONS));GetTextMetricsW(c->dc,&tm);
    DWORD bytes=GetGlyphOutlineW(c->dc,code,GGO_GRAY8_BITMAP,&m,0,NULL,&same);
    Glyph *g=&glyphs[nglyph++];
    *g=(Glyph){.code=code,.size=size};
    if(bytes==GDI_ERROR||!bytes)return g;
    g->mask=malloc(bytes);
    if(!g->mask)abort();
    GetGlyphOutlineW(c->dc,code,GGO_GRAY8_BITMAP,&m,bytes,g->mask,&same);
    g->w=m.gmBlackBoxX;g->h=m.gmBlackBoxY;
    // Offsets from the centre of the em square, where the icon was designed.
    g->x=m.gmptGlyphOrigin.x-m.gmCellIncX/2;
    g->y=tm.tmAscent-m.gmptGlyphOrigin.y-tm.tmHeight/2;
    return g;
}
// Thin icons in ClearType pick up coloured edges, so use plain grey coverage.
void draw_icon(Canvas *c,RECT area,RECT box,int size,int color,int code){
    Glyph *g=glyph(c,code,size);
    if(!g->mask)return;
    settle(c);
    int x=(box.left+box.right)/2+g->x,y=(box.top+box.bottom)/2+g->y,step=(g->w+3)&~3;
    RECT r=meet(area,(RECT){x,y,x+g->w,y+g->h});
    for(int j=r.top;j<r.bottom;j++)for(int i=r.left;i<r.right;i++){
        unsigned a=g->mask[(j-y)*step+i-x]*4u;
        DWORD *d=&c->bits[(size_t)j*c->w+i];
        if(a)*d=over(*d,color,a);
    }
}
// 0, 1 and 2 align one line left, centred and right. 3 wraps, 4 starts at the top.
void draw_label(Canvas *c,RECT area,RECT box,int size,int style,int color,int align,const wchar_t *s){
    HDC dc=c->dc;
    int n=(int)wcslen(s),room=box.right-box.left;
    if(!n)return;
    Extent *e=extent(dc,size,style,s,n);
    SetTextColor(dc,rgb(color));
    c->busy=1;
    if(align<3)OffsetRect(&box,0,-lift(size,style));
    int x=box.left+(align==1?(room-e->w)/2:align==2?room-e->w:0),y=box.top+(box.bottom-box.top-e->h)/2;
    if(style&(STEADY|SPACED)&&n<256&&align<3){
        int dx[256],lead;
        space_out(dc,style,s,n,dx,&lead);
        ExtTextOutW(dc,x+lead,y,ETO_CLIPPED,&area,s,n,dx);
        return;
    }
    // DrawText measures the text and sets a clip region, which takes several times as long.
    if(align<3&&e->plain&&e->w<=room){ExtTextOutW(dc,x,y,ETO_CLIPPED,&area,s,n,NULL);return;}
    IntersectClipRect(dc,area.left,area.top,area.right,area.bottom);
    DrawTextW(dc,s,-1,&box,DT_NOPREFIX|(align==3?DT_WORDBREAK|DT_EDITCONTROL:align==4?DT_SINGLELINE:DT_END_ELLIPSIS|DT_SINGLELINE|DT_VCENTER)
        |(align==1?DT_CENTER:align==2?DT_RIGHT:DT_LEFT));
    SelectClipRgn(dc,NULL);
}
// Blend towards a colour, from nothing at one edge to solid at the other.
static void draw_shade(Canvas *c,RECT area,RECT box,int color,int upward){
    settle(c);
    int h=max(1,box.bottom-box.top);
    for(int j=area.top;j<area.bottom;j++){
        int at=upward?box.bottom-1-j:j-box.top;
        unsigned a=(unsigned)(256*(at+1)/(h+1));
        DWORD *row=c->bits+(size_t)j*c->w;
        for(int i=area.left;i<area.right;i++)row[i]=over(row[i],color,a);
    }
}

static void put(Op op,Bytes p,size_t n){
    op.area=meet(op.area,clip);
    if(empty(op.area))return;
    if(nops==opcap){
        opcap=opcap?opcap*2:1024;
        ops=realloc(ops,opcap*sizeof(*ops));if(!ops)abort();
    }
    union{float f;uint32_t u;}x={op.x},y={op.y},w={op.w},h={op.h},r={op.r};
    uint64_t sum=mix(mix(op.kind+1,(uint64_t)(uint32_t)op.color<<32|(uint32_t)op.other),(uint64_t)x.u<<32|y.u);
    sum=mix(mix(sum,(uint64_t)w.u<<32|h.u),(uint64_t)r.u<<32|(uint32_t)(op.size<<16|op.style<<8|op.align));
    sum=mix(sum,(uint64_t)(uint32_t)op.box.left<<32|(uint32_t)op.box.top);
    sum=mix(sum,(uint64_t)(uint32_t)op.box.right<<32|(uint32_t)op.box.bottom);
    sum=mix(sum,(uint64_t)(uint32_t)op.area.left<<32|(uint32_t)op.area.top);
    sum=mix(sum,(uint64_t)(uint32_t)op.area.right<<32|(uint32_t)op.area.bottom);
    if(n){
        if(textlen+n>textcap){
            textcap=(unsigned)(textlen+n)*2+4096;
            text=realloc(text,textcap);if(!text)abort();
        }
        memcpy(text+textlen,p,n);
        op.at=textlen;op.len=(unsigned)n;textlen+=(unsigned)n;
        for(size_t i=0;i<n;i+=8){uint64_t v=0;memcpy(&v,p+i,min(8,n-i));sum=mix(sum,v);}
    }
    ops[nops++]=op;
    for(int j=op.area.top/TILE;j<=(op.area.bottom-1)/TILE;j++)
        for(int i=op.area.left/TILE;i<=(op.area.right-1)/TILE;i++)
            fresh[j*cols+i]=mix(fresh[j*cols+i],sum);
}
void frame_repaint(void){if(shown)memset(shown,0xff,(size_t)cols*rows*sizeof(*shown));}
void frame_begin(int w,int h){
    w=max(1,w);h=max(1,h);
    if(canvas_size(&screen,w,h)){
        cols=(w+TILE-1)/TILE;rows=(h+TILE-1)/TILE;
        free(fresh);free(shown);
        fresh=malloc((size_t)cols*rows*sizeof(*fresh));
        shown=malloc((size_t)cols*rows*sizeof(*shown));
        if(!fresh||!shown)abort();
        frame_repaint();
    }
    memset(fresh,0,(size_t)cols*rows*sizeof(*fresh));
    nops=0;textlen=0;
    frame_view(NULL,0);
}
static void repaint(RECT r){
    for(int i=0;i<nops;i++){
        Op *o=&ops[i];
        RECT a=meet(r,o->area);
        if(empty(a))continue;
        if(o->kind==SHAPE)draw_fill(&screen,a,o->x,o->y,o->w,o->h,o->r,o->color,o->other,o->style,o->size);
        else if(o->kind==HALO)draw_halo(&screen,a,o->x,o->y,o->w,o->h,o->r,o->size,o->align,o->color,o->style);
        else if(o->kind==VEIL)draw_veil(&screen,a,o->x,o->y,o->w,o->h,o->r,o->color,o->style);
        else if(o->kind==SHADE)draw_shade(&screen,a,o->box,o->color,o->style);
        else{
            wchar_t s[1024];
            int n=MultiByteToWideChar(CP_UTF8,0,(char*)text+o->at,(int)min(o->len,1000),s,1023);
            s[max(0,n)]=0;
            if(o->kind==ICON)draw_icon(&screen,a,o->box,o->size,o->color,s[0]);
            else draw_label(&screen,a,o->box,o->size,o->style,o->color,o->align,s);
        }
    }
}
void frame_end(HWND window){
    RECT list[128];int n=0;
    for(int j=0;j<rows;j++)for(int i=0;i<cols;i++){
        if(fresh[j*cols+i]==shown[j*cols+i])continue;
        int from=i;
        while(i<cols&&fresh[j*cols+i]!=shown[j*cols+i])i++;
        RECT r={from*TILE,j*TILE,min(screen.w,i*TILE),min(screen.h,(j+1)*TILE)};
        int k=n-1;
        while(k>=0&&!(list[k].bottom==r.top&&list[k].left==r.left&&list[k].right==r.right))k--;
        if(k>=0)list[k].bottom=r.bottom;
        else if(n<128)list[n++]=r;
        else{
            for(k=1;k<n;k++)UnionRect(&list[0],&list[0],&list[k]);
            UnionRect(&list[0],&list[0],&r);n=1;
        }
    }
    if(!n)return;
    for(int k=0;k<n;k++)repaint(list[k]);
    settle(&screen);
    uint64_t *swap=shown;shown=fresh;fresh=swap;
    if(!IsWindowVisible(window))return;
    HDC out=GetDC(window);
    for(int k=0;k<n;k++)BitBlt(out,list[k].left,list[k].top,list[k].right-list[k].left,
        list[k].bottom-list[k].top,screen.dc,list[k].left,list[k].top,SRCCOPY);
    ReleaseDC(window,out);
    GdiFlush();
}
void frame_show(HDC out){if(screen.map)BitBlt(out,0,0,screen.w,screen.h,screen.dc,0,0,SRCCOPY);}
RECT frame_clip(void){return clip;}
void frame_view(const RECT *view,int dy){
    clip=(RECT){0,0,screen.w,screen.h};
    if(view)clip=meet(clip,*view);
    shift=dy;
}
int frame_y(int y){return px(y)+shift;}
void frame_fill(float x,float y,float w,float h,float r,int color,int other,int across,int rim){
    if(w<=0||h<=0)return;
    RECT area={(int)floorf(x),(int)floorf(y),(int)ceilf(x+w),(int)ceilf(y+h)};
    put((Op){.kind=SHAPE,.area=area,.x=x,.y=y,.w=w,.h=h,.r=r,.color=color,.other=other,.style=across,.size=rim},NULL,0);
}
void frame_shape(float x,float y,float w,float h,float r,int color){frame_fill(x,y,w,h,r,color,color,0,0);}
void frame_halo(float x,float y,float w,float h,float r,int soft,int drop,int color,int strength){
    if(strength<=0)return;
    RECT area={(int)floorf(x)-soft,(int)floorf(y)-soft+drop,(int)ceilf(x+w)+soft,(int)ceilf(y+h)+soft+drop};
    put((Op){.kind=HALO,.area=area,.x=x,.y=y,.w=w,.h=h,.r=r,.size=soft,.align=drop,.color=color,.style=min(255,strength)},NULL,0);
}
void frame_veil(float x,float y,float w,float h,float r,int color,int alpha){
    if(w<=0||h<=0||alpha<=0)return;
    RECT area={(int)floorf(x),(int)floorf(y),(int)ceilf(x+w),(int)ceilf(y+h)};
    put((Op){.kind=VEIL,.area=area,.x=x,.y=y,.w=w,.h=h,.r=r,.color=color,.style=min(255,alpha)},NULL,0);
}
void frame_text(RECT box,int size,int style,int color,int align,Bytes p,size_t n){
    if(!n)return;
    put((Op){.kind=style==ICONS?ICON:LABEL,.area=box,.box=box,.size=size,.style=style,.color=color,.align=align},p,n);
}

void frame_shade(RECT r,int color,int upward){
    put((Op){.kind=SHADE,.area=r,.box=r,.color=color,.style=upward},NULL,0);
}
void win_veil(int x,int y,int w,int h,int r,int color,int alpha){
    frame_veil((float)px(x),(float)frame_y(y),(float)(px(x+w)-px(x)),(float)(frame_y(y+h)-frame_y(y)),r*dpi/96.f,color,alpha);
}
void win_text(int x,int y,int w,int h,int size,int style,int color,int align,Bytes p,size_t n){
    frame_text((RECT){px(x),frame_y(y),px(x+w),frame_y(y+h)},size,style,color,align,p,n);
}
int win_measure(int size,int style,Bytes p,size_t n);
// Words that fill with another colour from the left, as on a karaoke screen. share is out of 1000.
void win_sung(int x,int y,int w,int h,int size,int style,int rest,int done,int share,Bytes p,size_t n){
    RECT was=clip;
    int at=px(x)+MulDiv(px(win_measure(size,style,p,n)),share,1000);
    clip.left=max(was.left,at);
    win_text(x,y,w,h,size,style,rest,0,p,n);
    clip=was;clip.right=min(was.right,at);
    win_text(x,y,w,h,size,style,done,0,p,n);
    clip=was;
}
// A vertical line that glides between pixels. x is in 1/256 of a unit.
void win_beam(int x,int y,int h,int color){
    float at=roundf(x*(float)dpi/96/256*8)/8,one=dpi/96.f;
    frame_halo(at-one,(float)px(y),2*one,(float)(px(y+h)-px(y)),one,px(11),0,GOLD,96);
    frame_shape(at-one,(float)px(y),2*one,(float)(px(y+h)-px(y)),0,color);
    frame_shape(at-4*one,(float)px(y)-one,8*one,5*one,2*one,color);
}
int win_measure(int size,int style,Bytes p,size_t n){
    if(!screen.dc)return 0;
    wchar_t s[512];
    int len=MultiByteToWideChar(CP_UTF8,0,(const char*)p,(int)min(n,500),s,511);
    return dp(extent(screen.dc,size,style,s,len)->w+px(1)-1);
}
