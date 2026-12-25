// Quick voice takes: records the microphone while the beat plays, and plays a take next to the beat.
#include "van.h"
#include <mmsystem.h>
#include <math.h>
#include <stdio.h>
#define PARTS 8
#define RATE 44100
static HWAVEIN input;
static WAVEHDR part[PARTS];
static short piece[PARTS][RATE/10];
static short *voice;
static size_t used,room;
static int recording,fake,loud,skip;
static double began;
// A take that is being heard.
static HWAVEOUT speaker;
static WAVEHDR whole;
static short *heard;
static int heardMs;

static void keep(const short *p,size_t n){
    if(used+n>room){
        room=(used+n)*2+RATE;
        short *more=realloc(voice,room*sizeof(*voice));if(!more)return;
        voice=more;
    }
    memcpy(voice+used,p,n*sizeof(*p));used+=n;
    int top=0;
    for(size_t i=0;i<n;i++)top=max(top,abs(p[i]));
    loud=max(top*1000/32768,loud*7/10);
}
// The app asks many times a second, so full pieces never wait long.
static void collect(int again){
    if(!recording||fake)return;
    static int next;
    if(again<0){next=0;return;}
    while(part[next].dwFlags&WHDR_DONE&&part[next].dwFlags&WHDR_PREPARED){
        keep(piece[next],part[next].dwBytesRecorded/2);
        part[next].dwFlags&=~WHDR_DONE;part[next].dwBytesRecorded=0;
        if(!again||waveInAddBuffer(input,&part[next],sizeof(WAVEHDR)))part[next].dwFlags&=~WHDR_PREPARED;
        next=(next+1)%PARTS;
    }
}
static int begin_take(void){
    if(recording)return 0;
    used=0;loud=skip=0;
    // Tests hum instead of listening to the room.
    fake=GetEnvironmentVariableW(L"VAN_TEST_MIC",NULL,0)!=0;
    if(!fake){
        WAVEFORMATEX f={WAVE_FORMAT_PCM,1,RATE,RATE*2,2,16,0};
        if(waveInOpen(&input,WAVE_MAPPER,&f,0,0,CALLBACK_NULL))return 0;
        for(int i=0;i<PARTS;i++){
            part[i]=(WAVEHDR){.lpData=(LPSTR)piece[i],.dwBufferLength=sizeof(piece[i])};
            waveInPrepareHeader(input,&part[i],sizeof(WAVEHDR));waveInAddBuffer(input,&part[i],sizeof(WAVEHDR));
        }
        recording=1;collect(-1);
        if(waveInStart(input)){recording=0;waveInReset(input);waveInClose(input);return 0;}
    }
    recording=1;began=now_ms();
    return 1;
}
static int end_take(Bytes path,size_t length){
    if(!recording)return -1;
    if(fake){
        size_t n=(size_t)((now_ms()-began)*RATE/1000);
        for(size_t i=0;i<n;i++){short s=(short)(9000*sin(i*6.2832*330/RATE)*(.5+.5*sin(i*6.2832*2/RATE)));keep(&s,1);}
    }else{
        waveInStop(input);Sleep(20);collect(0);
        waveInReset(input);
        for(int i=0;i<PARTS;i++)if(part[i].dwFlags&WHDR_PREPARED)waveInUnprepareHeader(input,&part[i],sizeof(WAVEHDR));
        waveInClose(input);
    }
    recording=0;
    if(!path)return -1;
    size_t from=min(used,(size_t)((double)max(0,skip)*RATE/1000)),n=used-from;
    if(n<RATE/5)return 0;
    struct { char riff[4];unsigned all;char wave[8];unsigned head;unsigned short pcm,channels;unsigned rate,bytes;unsigned short block,bits;char data[4];unsigned size; }
        h={"RIFF",(unsigned)(36+n*2),"WAVEfmt ",16,1,1,RATE,RATE*2,2,16,"data",(unsigned)(n*2)};
    _Static_assert(sizeof(h)==44,"the head of a wave file");
    unsigned char *wave=malloc(sizeof(h)+n*2);if(!wave)return -1;
    memcpy(wave,&h,sizeof(h));memcpy(wave+sizeof(h),voice+from,n*2);
    win_keep(TAKE_WAVE,0,path,length,NULL,0,wave,sizeof(h)+n*2);free(wave);
    // Usually it is there right away. When a virus scanner still looks at it, it has been written all the same.
    return win_kept(TAKE_WAVE,400)==2?-1:(int)(n*1000/RATE);
}
static void hush(void){
    if(speaker){waveOutReset(speaker);waveOutUnprepareHeader(speaker,&whole,sizeof(whole));waveOutClose(speaker);speaker=NULL;}
    free(heard);heard=NULL;heardMs=0;
}
static int prepare(const wchar_t *path,int from){
    hush();win_kept(TAKE_WAVE,20000);
    FILE *f=NULL;unsigned char head[44];
    if(_wfopen_s(&f,path,L"rb")||!f)return -1;
    unsigned bytes=0;
    if(fread(head,1,44,f)==44&&!memcmp(head,"RIFF",4)&&!memcmp(head+36,"data",4))memcpy(&bytes,head+40,4);
    if(bytes<4||bytes>400u*1024*1024||!(heard=malloc(bytes))){fclose(f);return -1;}
    size_t n=fread(heard,2,bytes/2,f);fclose(f);
    if(testing)memset(heard,0,bytes);        // tests never make a sound
    size_t skipped=min(n,(size_t)((double)max(0,from)*RATE/1000));
    WAVEFORMATEX w={WAVE_FORMAT_PCM,1,RATE,RATE*2,2,16,0};
    if(n==skipped||waveOutOpen(&speaker,WAVE_MAPPER,&w,0,0,CALLBACK_NULL)){speaker=NULL;hush();return -1;}
    waveOutPause(speaker);
    whole=(WAVEHDR){.lpData=(LPSTR)(heard+skipped),.dwBufferLength=(DWORD)((n-skipped)*2)};
    waveOutPrepareHeader(speaker,&whole,sizeof(whole));
    if(waveOutWrite(speaker,&whole,sizeof(whole))){hush();return -1;}
    heardMs=(int)((n-skipped)*1000/RATE);
    return heardMs;
}
// 0 record, 1 stop and write the file, 2 loudness, 3 milliseconds recorded, 4 throw it away,
// 5 get a file ready, 6 let it sound, 7 silence, 8 how far it is or -1 after the end,
// 9 the beat has played ms so far: what was recorded before it started gets cut off.
int win_take(int cmd,int ms,Bytes p,size_t n){
    wchar_t *path=NULL;int out=0;
    collect(1);
    switch(cmd){
    case 0:return begin_take();
    case 1:return end_take(p,n);
    case 2:return fake&&recording?(int)(500+400*sin(now_ms()/90)):loud;
    case 3:return recording?max(0,(int)(now_ms()-began)-skip):0;
    case 4:end_take(NULL,0);return 0;
    case 5:path=wide(p,n);out=prepare(path,ms);free(path);return out;
    case 6:return speaker&&!waveOutRestart(speaker);
    case 7:hush();return 0;
    case 8:{
        if(!speaker||whole.dwFlags&WHDR_DONE)return -1;
        MMTIME t={.wType=TIME_SAMPLES};
        if(waveOutGetPosition(speaker,&t,sizeof(t)))return -1;
        return (int)(t.wType==TIME_BYTES?t.u.cb/2*1000.0/RATE:t.wType==TIME_MS?t.u.ms:t.u.sample*1000.0/RATE);
    }
    case 9:skip=(int)(now_ms()-began)-ms;return 0;
    }
    return -1;
}
