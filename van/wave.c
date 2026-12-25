// Windows Media Foundation decodes the attached beat on a worker thread.
// The audio stays in memory up to a limit, so play, seek and loop begin at
// once. Longer beats, or a beat that is still being decoded, play through MCI.
#include "van.h"
#include <mmsystem.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <math.h>
#include <process.h>
#define BINS 4096
#define PCM_LIMIT (96u*1024*1024)
#define RELEASE(o) do { if(o){ (o)->lpVtbl->Release(o); (o)=NULL; } } while(0)
typedef struct { LONG generation; wchar_t path[]; } Job;
static SRWLOCK gate=SRWLOCK_INIT;
static volatile LONG generation;
static int status;
static int length_ms;
static unsigned short peaks[BINS];
static double readyAt;
static HANDLE decoded;
static Tempo tempo;
static int volume=80;

// Only the UI thread clears the cache. The decoder publishes it once under gate.
static BYTE *pcm;
static unsigned pcmRate,pcmChannels,pcmFrames;

// The output device stays open while its format fits. Reopening it for every
// click would stall the window for tens of milliseconds.
enum { SILENT, MEMORY, MCI };
static HWAVEOUT output;
static WAVEFORMATEX format;
static WAVEHDR parts[2];
static wchar_t beat[32768];
static int source,opened,looping,from,low,high,held;
static double loopMs,anchor,asked,reached;
static int moving;

static void silence(void){
    if(source==MEMORY){
        waveOutReset(output);
        for(int i=0;i<2;i++)if(parts[i].dwFlags&WHDR_PREPARED)
            waveOutUnprepareHeader(output,&parts[i],sizeof(WAVEHDR));
        memset(parts,0,sizeof(parts));
    }else if(source==MCI)mciSendStringW(L"stop beat",NULL,0,NULL);
    source=SILENT;
}
static unsigned __stdcall close_output(void *device){waveOutClose((HWAVEOUT)device);return 0;}
static void retire(void){
    silence();
    if(!output)return;
    uintptr_t thread=_beginthreadex(NULL,0,close_output,output,0,NULL);
    if(thread)CloseHandle((HANDLE)thread);else waveOutClose(output);
    output=NULL;
}
static int number(const wchar_t *query){
    wchar_t out[64];
    return mciSendStringW(query,out,64,NULL)?-1:_wtoi(out);
}
// People hear loudness in ratios, so the slider follows a curve.
void sound_level(void){
    double part=testing?0:volume/100.0;     // tests never make a sound
    DWORD level=(DWORD)(65535*part*part);
    if(output)waveOutSetVolume(output,level|level<<16);
    if(opened){wchar_t buf[64];swprintf_s(buf,64,L"setaudio beat volume to %d",(int)(1000*part*part));mciSendStringW(buf,NULL,0,NULL);}
}
// The length of a file in milliseconds, read from its header.
static int probe(const wchar_t *path){
    static int ready;
    IMFSourceReader *rd=NULL;PROPVARIANT v;int ms=-1;
    if(!ready){if(FAILED(MFStartup(MF_VERSION,MFSTARTUP_LITE)))return -1;ready=1;}
    if(FAILED(MFCreateSourceReaderFromURL(path,NULL,&rd)))return -1;
    PropVariantInit(&v);
    IMFMediaType *kind=NULL;
    if(SUCCEEDED(IMFSourceReader_GetNativeMediaType(rd,MF_SOURCE_READER_FIRST_AUDIO_STREAM,0,&kind))
        &&SUCCEEDED(IMFSourceReader_GetPresentationAttribute(rd,MF_SOURCE_READER_MEDIASOURCE,&MF_PD_DURATION,&v))
        &&v.uhVal.QuadPart/10000<INT32_MAX)ms=(int)(v.uhVal.QuadPart/10000);
    PropVariantClear(&v);RELEASE(kind);RELEASE(rd);
    return ms;
}
static int open_mci(void){
    if(opened)return 1;
    static wchar_t buf[33000];
    size_t n=wcslen(beat);
    if(!n)return 0;
    swprintf_s(buf,33000,L"open \"%ls\" type %ls alias beat",beat,
        n>4&&!_wcsicmp(beat+n-4,L".wav")?L"waveaudio":L"mpegvideo");
    if(mciSendStringW(buf,NULL,0,NULL))return 0;
    opened=1;
    mciSendStringW(L"set beat time format milliseconds",NULL,0,NULL);
    return 1;
}
static void close_mci(void){
    if(opened)mciSendStringW(L"close beat",NULL,0,NULL);
    opened=0;
}
static unsigned frame_at(int ms){
    return (unsigned)min((uint64_t)pcmFrames,((uint64_t)max(0,ms)*pcmRate+999)/1000);
}
static int queue_part(int i,unsigned first,unsigned end,int loop){
    parts[i]=(WAVEHDR){.lpData=(LPSTR)(pcm+(size_t)first*pcmChannels*2),
        .dwBufferLength=(end-first)*pcmChannels*2,
        .dwFlags=loop?WHDR_BEGINLOOP|WHDR_ENDLOOP:0,.dwLoops=loop?0xffffffff:0};
    return !waveOutPrepareHeader(output,&parts[i],sizeof(WAVEHDR))&&!waveOutWrite(output,&parts[i],sizeof(WAVEHDR));
}
static int play_memory(int pos,int start,int end,int loop){
    AcquireSRWLockShared(&gate);
    int busy=status==0;
    ReleaseSRWLockShared(&gate);
    if(busy)WaitForSingleObject(decoded,250);
    AcquireSRWLockShared(&gate);
    int ready=pcm!=NULL;
    ReleaseSRWLockShared(&gate);
    if(!ready)return 0;
    WAVEFORMATEX want={WAVE_FORMAT_PCM,(WORD)pcmChannels,pcmRate,pcmRate*pcmChannels*2,(WORD)(pcmChannels*2),16,0};
    unsigned a=frame_at(start),b=frame_at(end),at=frame_at(pos);
    if(at>=b)return 0;
    // A device that was unplugged meanwhile refuses the audio: reopen it once.
    for(int attempt=0;attempt<2;attempt++){
        if(output&&(attempt||memcmp(&want,&format,sizeof(want))))retire();
        if(!output&&waveOutOpen(&output,WAVE_MAPPER,&want,0,0,CALLBACK_NULL)){output=NULL;return 0;}
        format=want;source=MEMORY;sound_level();
        waveOutPause(output);
        // When resuming inside a loop, play the remaining tail once first.
        int queued=loop?(at==a||queue_part(0,at,b,0))&&queue_part(1,a,b,1):queue_part(1,at,b,0);
        if(queued&&!waveOutRestart(output)){loopMs=(b-a)*1000.0/pcmRate;return 1;}
        silence();
    }
    return 0;
}
static int play(int pos,int start,int end,int loop){
    silence();
    from=pos;low=start;high=end;looping=loop;held=pos;
    moving=0;asked=reached=0;
    if(play_memory(pos,start,end,loop))return 0;
    if(!open_mci())return -1;
    wchar_t buf[128];
    // MCI cannot loop by itself. The app starts the next pass when this one ends.
    looping=0;
    swprintf_s(buf,128,loop?L"play beat from %d to %d":L"play beat from %d",pos,end);
    if(mciSendStringW(buf,NULL,0,NULL))return -1;
    source=MCI;sound_level();
    return 0;
}
static double heard(void){
    if(source==MCI){int at=number(L"status beat position");return at<0?-1:at-from;}
    MMTIME t={.wType=TIME_SAMPLES};
    if(waveOutGetPosition(output,&t,sizeof(t)))return -1;
    double frames=t.wType==TIME_BYTES?(double)t.u.cb/(pcmChannels*2):t.wType==TIME_MS?t.u.ms*(double)pcmRate/1000:t.u.sample;
    return frames*1000/pcmRate;
}
// Devices report their position in steps. Follow a steady clock and pull it
// gently towards the device, so the playhead moves evenly on every refresh.
static double elapsed(void){
    double now=now_ms();
    if(!moving||now-asked>=40){
        double real=heard();
        asked=now;
        if(real<0)return reached;
        if(!moving){
            if(real<=0)return 0;
            moving=1;anchor=now-real;
        }else{
            double drift=now-anchor-real;
            anchor+=fabs(drift)>80?drift:drift*.15;
        }
    }
    reached=max(reached,now-anchor);
    return reached;
}
int sound_position(void){
    if(!source)return held;
    double at=elapsed();
    if(looping)return low+(int)fmod(from-low+at,loopMs);
    return min(high,from+(int)at);
}
static int playing(void){
    static double checked;
    static int last;
    if(source==MEMORY)return !(parts[1].dwFlags&WHDR_DONE);
    if(source!=MCI)return 0;
    if(moving&&now_ms()-checked<25)return last;
    wchar_t mode[64];
    checked=now_ms();
    last=!mciSendStringW(L"status beat mode",mode,64,NULL)&&!_wcsicmp(mode,L"playing");
    return last;
}
int win_segment(int pos,int start,int end){
    if(start<0||pos<start||pos>=end)return -1;
    return play(pos,start,end,1);
}
static void analyze_file(const wchar_t *path);
int win_duration(void);
int win_audio(int cmd,int ms,Bytes p,size_t n){
    if(checking)return 0;
    switch(cmd){
    case 0:silence();close_mci();analyze_file(NULL);beat[0]=0;held=0;return 0;
    case 1:{
        silence();close_mci();held=0;
        wchar_t *s=wide(p,n);
        wcsncpy_s(beat,32768,s,_TRUNCATE);free(s);
        // A remembered length saves opening the file twice when switching sessions.
        if(ms>0){
            if(GetFileAttributesW(beat)==INVALID_FILE_ATTRIBUTES)return -1;
            analyze_file(beat);return ms;
        }
        int long_=probe(beat);
        if(long_<=0){if(!open_mci())return -1;long_=number(L"status beat length");}
        analyze_file(beat);
        return long_;
    }
    case 2:{int end=win_duration();return play(ms,0,end>0?end:0x7fffffff,0);}
    case 3:held=ms;return 0;
    case 4:held=sound_position();silence();return 0;
    case 5:return sound_position();
    case 6:return playing();
    case 7:if(source==MEMORY&&looping)waveOutBreakLoop(output);return 0;
    case 8:volume=max(0,min(100,ms));sound_level();return 0;
    }
    return -1;
}

static unsigned __stdcall analyze(void *ctx){
    Job *job=ctx;
    IMFSourceReader *rd=NULL;
    IMFMediaType *want=NULL,*fmt=NULL;
    IMFSample *sample=NULL;
    IMFMediaBuffer *buffer=NULL;
    unsigned short *env=NULL;
    BYTE *audio=NULL;
    size_t bytes=0,capacity=0;
    int cache=1;
    size_t count=0,cap=0;
    uint64_t samples=0;
    unsigned rate=0,channels=0,bits=0;
    int complete=0,co=0,mf=0;
    const DWORD stream=MF_SOURCE_READER_FIRST_AUDIO_STREAM;
#define TRY(expr) if(FAILED(expr))goto finish
    TRY(CoInitializeEx(NULL, COINIT_MULTITHREADED)); co=1;
    TRY(MFStartup(MF_VERSION,MFSTARTUP_LITE)); mf=1;
    TRY(MFCreateSourceReaderFromURL(job->path,NULL,&rd));
    TRY(IMFSourceReader_SetStreamSelection(rd,MF_SOURCE_READER_ALL_STREAMS,FALSE));
    TRY(IMFSourceReader_SetStreamSelection(rd,stream,TRUE));
    TRY(MFCreateMediaType(&want));
    TRY(IMFMediaType_SetGUID(want,&MF_MT_MAJOR_TYPE,&MFMediaType_Audio));
    TRY(IMFMediaType_SetGUID(want,&MF_MT_SUBTYPE,&MFAudioFormat_PCM));
    TRY(IMFMediaType_SetUINT32(want,&MF_MT_AUDIO_BITS_PER_SAMPLE,16));
    TRY(IMFSourceReader_SetCurrentMediaType(rd,stream,NULL,want));
    TRY(IMFSourceReader_GetCurrentMediaType(rd,stream,&fmt));
    TRY(IMFMediaType_GetUINT32(fmt,&MF_MT_AUDIO_SAMPLES_PER_SECOND,&rate));
    TRY(IMFMediaType_GetUINT32(fmt,&MF_MT_AUDIO_NUM_CHANNELS,&channels));
    TRY(IMFMediaType_GetUINT32(fmt,&MF_MT_AUDIO_BITS_PER_SAMPLE,&bits));
    if(bits!=16||!rate||rate>768000||!channels||channels>64)goto finish;
    unsigned stride=max(1,rate/100)*channels,used=0,peak=0;
    while(InterlockedCompareExchange(&generation,0,0)==job->generation){
        DWORD flags=0;
        TRY(IMFSourceReader_ReadSample(rd,stream,0,NULL,&flags,NULL,&sample));
        if(flags&MF_SOURCE_READERF_ERROR)goto finish;
        if(sample){
            TRY(IMFSample_ConvertToContiguousBuffer(sample,&buffer));
            BYTE *data=NULL;DWORD len=0;
            TRY(IMFMediaBuffer_Lock(buffer,&data,NULL,&len));
            samples+=len/2;
            if(cache&&len){
                size_t needBytes=bytes+len;
                if(needBytes>capacity){
                    capacity=min(PCM_LIMIT,max(needBytes,capacity*2+1048576));
                    BYTE *tmp=needBytes<=capacity?realloc(audio,capacity):NULL;
                    if(tmp)audio=tmp;
                    else{free(audio);audio=NULL;cache=0;}
                }
                if(cache){memcpy(audio+bytes,data,len);bytes+=len;}
            }
            size_t need=count+len/2/stride+3;
            if(need>cap){
                cap=max(need,cap*2+2048);
                unsigned short *newer=cap<=16000000?realloc(env,cap*sizeof(*env)):NULL;
                if(!newer){IMFMediaBuffer_Unlock(buffer);goto finish;}
                env=newer;
            }
            const short *p=(const short*)data;
            for(DWORD j=0;j<len/2;j++){
                unsigned mag=abs(p[j]);
                if(mag>peak)peak=mag;
                if(++used==stride){env[count++]=(unsigned short)peak;peak=used=0;}
            }
            IMFMediaBuffer_Unlock(buffer);RELEASE(buffer);RELEASE(sample);
        }
        if(flags&MF_SOURCE_READERF_ENDOFSTREAM){
            if(used&&env)env[count++]=(unsigned short)peak;
            complete=count>0;break;
        }
    }
finish:
    RELEASE(buffer);RELEASE(sample);RELEASE(fmt);RELEASE(want);RELEASE(rd);
    if(mf)MFShutdown();
    if(co)CoUninitialize();
    AcquireSRWLockExclusive(&gate);
    if(generation==job->generation){
        status=complete?1:-1;
        readyAt=now_ms();
        if(complete){
            if(audio){
                pcm=audio;audio=NULL;pcmRate=rate;pcmChannels=channels;
                pcmFrames=(unsigned)(bytes/(channels*2));
            }
            uint64_t duration=samples*1000/(rate*channels);
            if(duration>0&&duration<INT32_MAX)length_ms=(int)duration;
            unsigned largest=1;
            for(size_t i=0;i<count;i++)if(env[i]>largest)largest=env[i];
            for(size_t i=0;i<BINS;i++){
                size_t a=i*count/BINS,b=(i+1)*count/BINS;
                unsigned v=env[a];
                for(size_t j=a+1;j<b;j++)if(env[j]>v)v=env[j];
                peaks[i]=(unsigned short)(v*1000/largest);
            }
        }
    }
    int current=generation==job->generation;
    if(current)SetEvent(decoded);
    ReleaseSRWLockExclusive(&gate);
    if(current)beat_ready();
    if(current&&complete){
        // Reading needs no copy: the samples stay until the UI thread gets the lock for itself.
        Tempo found={0};
        AcquireSRWLockShared(&gate);
        if(generation==job->generation&&pcm)found=find_tempo((const short*)pcm,pcmRate,pcmChannels,pcmFrames,&generation,job->generation);
        ReleaseSRWLockShared(&gate);
        AcquireSRWLockExclusive(&gate);
        if(generation==job->generation)tempo=found;
        ReleaseSRWLockExclusive(&gate);
        if(found.bpm)beat_ready();
    }
    free(audio);free(env);free(job);
    return 0;
}
static void analyze_file(const wchar_t *path){
    if(!decoded)decoded=CreateEventW(NULL,TRUE,FALSE,NULL);
    LONG n=InterlockedIncrement(&generation);     // first, so that a worker with the lock stops early
    AcquireSRWLockExclusive(&gate);
    ResetEvent(decoded);
    free(pcm);pcm=NULL;pcmFrames=0;tempo=(Tempo){0};
    status=path?0:-1;
    length_ms=0;
    if(path){
        size_t bytes=(wcslen(path)+1)*sizeof(wchar_t);
        Job *job=malloc(sizeof(*job)+bytes);
        if(job){
            job->generation=n;memcpy(job->path,path,bytes);
            uintptr_t thread=_beginthreadex(NULL,0,analyze,job,0,NULL);
            if(thread)CloseHandle((HANDLE)thread);
            else{free(job);status=-1;}
        }else status=-1;
    }
    ReleaseSRWLockExclusive(&gate);
}
int win_duration(void){
    AcquireSRWLockShared(&gate);int ms=length_ms;ReleaseSRWLockShared(&gate);
    return ms;
}
// 0 beats per minute in tenths, 1 where the first bar starts, 2 how sure that is.
int win_tempo(int key){
    AcquireSRWLockShared(&gate);Tempo t=tempo;ReleaseSRWLockShared(&gate);
    return key==0?t.bpm:key==1?t.start:t.sure;
}
Track beat_track(void){
    AcquireSRWLockShared(&gate);
    Track t={(const short*)pcm,pcmRate,pcmChannels,pcm?pcmFrames:0};
    ReleaseSRWLockShared(&gate);
    return t;
}
// How loud the beat is at a moment, from 0 to 1000.
int win_loudness(int ms){
    AcquireSRWLockShared(&gate);
    double at=status==1&&length_ms>0&&ms>=0&&ms<length_ms?(double)ms*BINS/length_ms:-1;
    int i=(int)at,v=at<0?0:(int)(peaks[i]+(peaks[min(BINS-1,i+1)]-peaks[i])*(at-i));
    ReleaseSRWLockShared(&gate);
    return v;
}
// The part that has played runs from amber to light gold. A loop greys out everything around it.
// aim is where the pointer rests, or -1: the bars on the way there light up.
int win_wave(int x,int y,int w,int h,int lo,int hi,int played,int aim,int loop){
    static int bars[2048],count;
    static LONG seen=-1;
    int n=max(1,min(2048,(w+2)/5));
    AcquireSRWLockShared(&gate);
    int state=status;
    double age=now_ms()-readyAt;
    if(state==1&&(seen!=generation||count!=n)){
        int top=1;
        seen=generation;count=n;
        for(int i=0;i<n;i++){
            size_t start=(size_t)i*BINS/n,end=(size_t)(i+1)*BINS/n;
            unsigned sum=0;
            for(size_t j=start;j<end;j++)sum+=peaks[j];
            bars[i]=end>start?(int)(sum/(end-start)):peaks[start];
            top=max(top,bars[i]);
        }
        for(int i=0;i<n;i++)bars[i]=bars[i]*1000/top;    // the loudest part fills the height
    }
    ReleaseSRWLockShared(&gate);
    if(state!=1)return state;
    // Let the bars rise once after decoding instead of popping in.
    double grow=1;
    if(age<260){grow=1-pow(1-max(0,age)/260,3);animate();}
    float unit=dpi/96.f;
    int looped=loop&&hi>lo;
    for(int i=0;i<n;i++){
        int at=i*5,out=looped&&(at<lo||at>=hi);
        float tall=(float)max(3,bars[i]*h/1000*grow)*unit;
        int color=out?0x33363f:at<=played?blend(0xffb03a,0xffdf7e,255*i/n):looped?loop:0x5b606e;
        if(aim>=0&&!out&&at>min(played,aim)&&at<=max(played,aim))color=blend(color,at<=played?INK:0xffffff,90);
        frame_shape(px(x+at)+0.f,px(y)-tall/2,3*unit,tall,1.5f*unit,color);
    }
    return 1;
}
