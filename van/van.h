// Shared by the C files. Blood only sees the win_* functions in native.blood.
#pragma once
#define COBJMACROS
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef const unsigned char *Bytes;

// Colours that both languages use. view.blood has the same ones.
#define INK 0x0c0d11       // the window behind the panels, and text fields
#define PAPER 0x14151b     // the page and the panels
#define BRIGHT 0xecedf2    // the letters of the lyrics
#define GOLD 0xffd351

// Numbers of events and buttons that C knows. ids.blood has all of them.
enum { CLOSED=1, WROTE, FRAME, TICK, DECODED, CARET, TITLED, NOTED, SEARCHED, FILTERED, OPEN_BEAT, PLAY, LOOP, WAVE,
       REPLAY, NEW_SONG, SAVE, DROPPED, COPY_ALL=24, SIDEBAR, PAGE_MENU, SECTION_MENU=30, STAGE_VIEW=40, HELP_VIEW, BACK,
       TAP=44, UNTAP, RECORD, STAMP=49, HANDLE_A=65, HANDLE_B, VOLUME=70, TAB_1, FIND=84, FOUND=86,
       GLANCE=47, MINIMIZE=91, MAXIMIZE, SHUT, DOUBLE_LINE, BIGGER=96, SMALLER, NORMAL_SIZE, LINE_UP=100, LINE_DOWN,
       KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_HOME, KEY_END, KEY_DELETE, PICK_1=110, PASTE=142, SETTLED=191, KEPT, NEWER,
       THUMBS=900, FLAGS=20000, LINES=30000, HEADS=40000, RIGHT=1000000, TYPED=2000000 };

// fonts.c
void load_fonts(void);

// draw.c: a pixel surface plus anti-aliased shapes, icons and GDI text.
// These functions use physical pixels, win_* functions use 96 DPI units.
enum { REGULAR, SEMIBOLD, LOGO, ICONS, MEDIUM, BOLD, STYLES };
#define STEADY 8           // with a style: digits of one width, so a running clock stands still
#define SPACED 16          // with a style: letters a little apart, for small headings
typedef struct { HDC dc; HBITMAP map; HGDIOBJ old; DWORD *bits; int w,h,busy; } Canvas;
extern int dpi;
int px(int n);
int dp(int n);
COLORREF rgb(int color);
int blend(int from,int to,int amount);
wchar_t *wide(Bytes p,size_t n);
HFONT font(int size,int style);
void forget_fonts(void);
int canvas_size(Canvas *c,int w,int h);
void canvas_free(Canvas *c);
int text_width(HDC dc,int size,int style,const wchar_t *s,int n);
void draw_shape(Canvas *c,RECT clip,float x,float y,float w,float h,float r,int color);
void draw_grade(Canvas *c,RECT clip,float x,float y,float w,float h,float r,int color,int other);
void draw_veil(Canvas *c,RECT clip,float x,float y,float w,float h,float r,int color,int alpha);
void draw_icon(Canvas *c,RECT clip,RECT box,int size,int color,int code);
void draw_label(Canvas *c,RECT clip,RECT box,int size,int style,int color,int align,const wchar_t *s);
void frame_begin(int w,int h);
void frame_end(HWND window);
void frame_repaint(void);
void frame_show(HDC out);
void frame_shape(float x,float y,float w,float h,float r,int color);
void frame_fill(float x,float y,float w,float h,float r,int color,int other,int across,int rim);
void frame_halo(float x,float y,float w,float h,float r,int soft,int drop,int color,int strength);
void frame_veil(float x,float y,float w,float h,float r,int color,int alpha);
void frame_shade(RECT box,int color,int upward);
void frame_text(RECT box,int size,int style,int color,int align,Bytes p,size_t n);
RECT frame_clip(void);
void frame_view(const RECT *view,int dy);
int frame_y(int y);

// win.c: the window, the keyboard, the pointer and the text fields.
// BEAT has no text field: the window itself holds the keyboard, and Space plays.
enum { TITLE, LYRICS, BEAT, SEARCH, FILTER, NOTES, FIELDS };
enum { SONGS, WORDS, VERSES, BOARD, TAKES, PANES };
// A view that glides towards its goal. Offsets are pixels.
typedef struct { RECT view; int content; double at,goal; } Pane;
extern HWND root,field[FIELDS];
extern RECT placed[FIELDS];
extern Pane pane[PANES];
extern int hidden,setting,testing,guest;
#define PACK(r) ((LRESULT)(r).left|(LRESULT)(r).top<<16|(LRESULT)(r).right<<32|(LRESULT)(r).bottom<<48)
extern double step,manualUntil;
double now_ms(void);
double toward(double at,double goal);
double limit_of(Pane *p);
void draw_thumb(int i);
void animate(void);
void beat_ready(void);
void post(int id);
void add_hit(RECT area,int id);
void add_tip(const wchar_t *s);
int hovered(void);
void clicked(int x,int y);
wchar_t *clip_text(void);  // a copy of the text on the clipboard, or NULL
int holder(void);          // the field that has the keyboard, or -1

// home.c: a place among the programs of this computer, and the file about errors.
void home_start(int number);
int asked_for(const wchar_t *what,int *number);
void watch_errors(int number);
unsigned char *whole_file(const wchar_t *from,DWORD *size);
int write_program(const wchar_t *to,const void *data,DWORD size);
int move_program(const wchar_t *to);

// update.c: newer versions. checking: this copy is one, and only shows that it runs on this computer.
extern int checking;
void update_start(int number);

// disk.c: writes files beside the window.
enum { TAKE_WAVE=4 };
void win_keep(int kind,int once,Bytes path,size_t n,Bytes copy,size_t m,Bytes data,size_t size);
int win_kept(int kind,int wait);
int put_file(const wchar_t *path,const void *data,DWORD size);     // at once, so never by the window

// page.c: the lyrics.
int page_start(void);
int page_words(int whole,wchar_t *out,int room);
void page_dress(void);
void page_changed(void);
void page_resized(int wider);
void page_reset(int empty);
wchar_t *document(int *length);
LRESULT page_spot(int id);
void paste_clean(HWND w);
void clean_text(wchar_t *s);

// wave.c: the beat as 16-bit samples. frames is 0 until all of it has been decoded.
typedef struct { const short *pcm; unsigned rate,channels,frames; } Track;
Track beat_track(void);
int sound_position(void);
void sound_level(void);

// tempo.c: finds the beats of the music.
typedef struct { int bpm,start,sure; } Tempo;      // bpm in tenths, start in milliseconds
Tempo find_tempo(const short *pcm,unsigned rate,unsigned channels,size_t frames,volatile LONG *generation,LONG mine);

// popup.c: questions, menus, hints and messages in windows of their own.
int popup_message(HWND owner,int quiet,const wchar_t *text,int question);
void menu_open(HWND owner,int quiet,POINT corner,int right,const wchar_t *items);
int menu_message(MSG *m);
void menu_close(void);
int menu_shown(void);
void hint_show(HWND owner,RECT near_,const wchar_t *text);
void hint_hide(void);
void toast_show(HWND owner,int quiet,int cx,int bottom,const wchar_t *text);
void toast_hide(void);
