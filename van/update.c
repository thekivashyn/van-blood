// Newer versions. A few seconds after the start, and every few hours after that, a thread asks the place where VẦN is
// handed out (RELEASES in about.blood). A newer version comes down beside this one. It has to carry our signature, and
// it has to show that it runs on this computer and opens the songs. Then it takes the place of this program on the disk,
// so it is what starts the next time, however this one ends. Nobody has to wait for it, and one click opens it at once.
// Only requests for these two files go out: no words, no code and no name.
#include "van.h"
#include <winhttp.h>
#include <bcrypt.h>
#include <process.h>
#include <stdio.h>

// The public half of the key in codes/khoa-ky.txt. release.py signs with the other half, so a stranger's program does
// not get in, whatever happens to the place where the files lie. People have this version: a new key would leave them
// without newer ones.
static const unsigned char signer[64]={
    0xb8,0x7b,0x4a,0x7e,0x91,0xb2,0xf8,0x66,0xdb,0x53,0x68,0x7d,0xfe,0x27,0x31,0xd6,
    0x3f,0x38,0x83,0xfb,0x77,0xf7,0x4e,0x57,0x7d,0x3b,0xe5,0x70,0x0d,0x6c,0xe8,0x96,
    0xae,0xa5,0xb7,0xf7,0x93,0x1c,0x0b,0x48,0x88,0xd9,0xf5,0x8b,0x1c,0x73,0x44,0x40,
    0x02,0x94,0x95,0x0a,0xf1,0x12,0x65,0xef,0x02,0xc1,0x91,0x19,0xb2,0xaa,0x80,0x15
};
enum { NOT_LOOKED, ASKING, LOADING, READY, BY_HAND, REFUSED, UNREACHED, NEWEST };      // newer.blood has the same
typedef struct { int number;DWORD size;unsigned char hash[32];wchar_t file[600]; } Note;
typedef struct { DWORD disk,high,low,size;FILETIME made; } Mark;
int checking;
static int version;
static Mark ours;                  // the file in our place: this program, or the newer one that this one put there
static wchar_t place[600];         // the note about the newest version
static HANDLE wake;
static volatile LONG state,newer,automatic,again;

// ---- Trust -----------------------------------------------------------------
static int digest(const void *p,size_t n,unsigned char *out){return !BCryptHash(BCRYPT_SHA256_ALG_HANDLE,NULL,0,(PUCHAR)p,(ULONG)n,out,32);}
static int is(const unsigned char *p,DWORD n,const unsigned char *hash){unsigned char seen[32];return p&&digest(p,n,seen)&&!memcmp(seen,hash,32);}
static int signed_by_us(const unsigned char *seen,const unsigned char *sign){
    struct { BCRYPT_ECCKEY_BLOB head;unsigned char point[64]; } key={{BCRYPT_ECDSA_PUBLIC_P256_MAGIC,32},{0}};
    BCRYPT_KEY_HANDLE k=NULL;
    memcpy(key.point,signer,64);
    if(BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE,NULL,BCRYPT_ECCPUBLIC_BLOB,&k,(PUCHAR)&key,sizeof(key),0))return 0;
    int yes=!BCryptVerifySignature(k,NULL,(PUCHAR)seen,32,(PUCHAR)sign,64,0);
    BCryptDestroyKey(k);return yes;
}
static int nibble(char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;}
static int unhex(const char *s,unsigned char *out,int n){
    for(int i=0;i<n;i++){
        int a=nibble(s[2*i]),b=a<0?-1:nibble(s[2*i+1]);
        if(b<0)return 0;
        out[i]=(unsigned char)(a<<4|b);
    }
    return 1;
}
// Lines of a name and a value, made by updates.py. Names that this version does not know are for later ones. The last
// line signs all the others.
static int understand(char *s,Note *n){
    unsigned char sign[64],seen[32];int a,b,c,parts=0;
    char *end=strstr(s,"\nsign ");
    if(!end||!unhex(end+6,sign,64)||!digest(s,(size_t)(end+1-s),seen)||!signed_by_us(seen,sign))return 0;
    *end=0;
    for(char *line=s,*next;line;line=next){
        next=strchr(line,'\n');if(next)*next++=0;
        if(sscanf_s(line,"version %d.%d.%d",&a,&b,&c)==3){n->number=a*10000+b*100+c;parts|=1;}
        else if(sscanf_s(line,"size %lu",&n->size)==1)parts|=2;
        else if(!strncmp(line,"sha256 ",7)&&unhex(line+7,n->hash,32))parts|=4;
        else if(!strncmp(line,"file ",5)&&MultiByteToWideChar(CP_UTF8,0,line+5,-1,n->file,600))parts|=8;
    }
    return parts==15&&n->size&&n->size<=64u<<20;
}

// ---- The web ---------------------------------------------------------------
// A whole file with a zero behind it, or NULL when there is none, or more than that.
static unsigned char *fetch(const wchar_t *from,DWORD most,DWORD *size){
    wchar_t host[256],path[1024],agent[32];
    URL_COMPONENTS u={.dwStructSize=sizeof(u),.lpszHostName=host,.dwHostNameLength=256,.lpszUrlPath=path,.dwUrlPathLength=1024};
    if(!WinHttpCrackUrl(from,0,0,&u))return NULL;
    swprintf_s(agent,32,L"VAN/%d.%d.%d",version/10000,version/100%100,version%100);
    DWORD status=0,n=sizeof(status),used=0,got=0;int whole=0;unsigned char *out=NULL;double end=now_ms()+10*60000;
    HINTERNET net=WinHttpOpen(agent,WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    HINTERNET there=net&&WinHttpSetTimeouts(net,10000,10000,20000,20000)?WinHttpConnect(net,host,u.nPort,0):NULL;
    HINTERNET ask=there?WinHttpOpenRequest(there,L"GET",path,NULL,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_REFRESH|(u.nScheme==INTERNET_SCHEME_HTTPS?WINHTTP_FLAG_SECURE:0)):NULL;
    if(ask&&WinHttpSendRequest(ask,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0)&&WinHttpReceiveResponse(ask,NULL)
        &&WinHttpQueryHeaders(ask,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&n,WINHTTP_NO_HEADER_INDEX)
        &&status==200&&(out=malloc((size_t)most+2))!=NULL)
        while(now_ms()<end&&WinHttpReadData(ask,out+used,min(most+1-used,65536u),&got)){
            if(!got){whole=1;break;}
            if((used+=got)>most)break;
        }
    if(ask)WinHttpCloseHandle(ask);
    if(there)WinHttpCloseHandle(there);
    if(net)WinHttpCloseHandle(net);
    if(!whole){free(out);return NULL;}
    out[used]=0;*size=used;return out;
}

// ---- Our place -------------------------------------------------------------
static int own(wchar_t *me){DWORD n=GetModuleFileNameW(NULL,me,MAX_PATH);return n&&n<MAX_PATH-8;}
static int mark(const wchar_t *file,Mark *m){
    BY_HANDLE_FILE_INFORMATION i;
    HANDLE f=CreateFileW(file,0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
    if(f==INVALID_HANDLE_VALUE)return 0;
    int ok=GetFileInformationByHandle(f,&i);CloseHandle(f);
    if(ok)*m=(Mark){i.dwVolumeSerialNumber,i.nFileIndexHigh,i.nFileIndexLow,i.nFileSizeLow,i.ftLastWriteTime};
    return ok;
}
static int may_replace(const wchar_t *me){
    wchar_t beside[MAX_PATH];swprintf_s(beside,MAX_PATH,L"%ls.new",me);
    HANDLE a=CreateFileW(me,DELETE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
    HANDLE b=CreateFileW(beside,GENERIC_WRITE|DELETE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_HIDDEN|FILE_FLAG_DELETE_ON_CLOSE,NULL);
    int yes=a!=INVALID_HANDLE_VALUE&&b!=INVALID_HANDLE_VALUE;
    if(a!=INVALID_HANDLE_VALUE)CloseHandle(a);
    if(b!=INVALID_HANDLE_VALUE)CloseHandle(b);
    return yes;
}
// What the last change of versions left behind. It could not go while the older program was still running.
static void sweep(void){
    wchar_t me[MAX_PATH],s[MAX_PATH];
    if(!own(me))return;
    swprintf_s(s,MAX_PATH,L"%ls.old",me);DeleteFileW(s);
    swprintf_s(s,MAX_PATH,L"%ls.new",me);DeleteFileW(s);
}
// The new program opens the songs out of sight, writes nothing, and ends with 0. Anything else is a reason to stay with
// this one. -1: the computer was too busy to tell.
static int64_t trial(const wchar_t *exe,int number){
    wchar_t line[MAX_PATH+32];STARTUPINFOW si={.cb=sizeof(si),.dwFlags=STARTF_USESHOWWINDOW,.wShowWindow=SW_HIDE};PROCESS_INFORMATION p;DWORD code=0;
    swprintf_s(line,MAX_PATH+32,L"\"%ls\" /check %d",exe,number);
    if(!CreateProcessW(exe,line,NULL,NULL,FALSE,BELOW_NORMAL_PRIORITY_CLASS,NULL,NULL,&si,&p))return GetLastError();
    int done=WaitForSingleObject(p.hProcess,120000)==WAIT_OBJECT_0&&GetExitCodeProcess(p.hProcess,&code);
    if(!done)TerminateProcess(p.hProcess,1);
    CloseHandle(p.hThread);CloseHandle(p.hProcess);
    return done?code:-1;
}
// Which version did not run here, and why, for whoever works on VẦN. A day later it gets another chance.
static int refusal(wchar_t *file){
    wchar_t at[MAX_PATH-40];DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",at,MAX_PATH-40);
    if(!n||n>=MAX_PATH-40)return 0;
    swprintf_s(file,MAX_PATH,L"%ls\\VanBlood\\ban-moi-loi.txt",at);return 1;
}
static int refused(int number){
    wchar_t file[MAX_PATH];WIN32_FILE_ATTRIBUTE_DATA i;FILETIME t;DWORD size=0;int a=0,b=0,c=0;
    if(!refusal(file)||!GetFileAttributesExW(file,GetFileExInfoStandard,&i))return 0;
    GetSystemTimeAsFileTime(&t);
    ULONGLONG then=(ULONGLONG)i.ftLastWriteTime.dwHighDateTime<<32|i.ftLastWriteTime.dwLowDateTime,now=(ULONGLONG)t.dwHighDateTime<<32|t.dwLowDateTime;
    if(now<then||now-then>24*36000000000ull)return 0;
    char s[128]="";unsigned char *data=whole_file(file,&size);
    if(data&&size<sizeof(s))memcpy(s,data,size);
    free(data);
    return sscanf_s(s,"VAN %d.%d.%d",&a,&b,&c)==3&&a*10000+b*100+c==number;
}
static void refuse(int number,int64_t why){
    wchar_t file[MAX_PATH];char s[128];
    int n=sprintf_s(s,128,"VAN %d.%d.%d: %08llx, VAN %d.%d.%d\r\n",number/10000,number/100%100,number%100,(unsigned long long)why,version/10000,version/100%100,version%100);
    if(refusal(file))put_file(file,s,(DWORD)n);
}

// ---- Looking ---------------------------------------------------------------
static int tell(int now){InterlockedExchange(&state,now);PostMessageW(root,WM_APP+7,0,0);return now;}
static int look(void){
    wchar_t me[MAX_PATH],fresh[MAX_PATH];Note n={0};DWORD size=0;Mark now;
    // When a newer one is in place already, only one that is newer still is worth a word.
    int waits=state==READY?(int)newer:0;
    if(!waits)tell(ASKING);
    char *s=(char*)fetch(place,8000,&size);
    int known=s&&understand(s,&n);
    free(s);
    if(waits&&(!known||n.number<=waits))return READY;
    if(!known)return tell(UNREACHED);
    if(n.number<=version)return tell(NEWEST);
    if(!waits)InterlockedExchange(&newer,n.number);
    int here=own(me)&&mark(me,&now);
    // Somebody put another program there. It is not ours to replace, and it is what starts the next time.
    if(here&&memcmp(&now,&ours,sizeof(now)))return waits?READY:tell(READY);
    if(!here||!may_replace(me))return waits?READY:tell(BY_HAND);
    if(refused(n.number))return waits?READY:tell(REFUSED);
    if(!waits)tell(LOADING);
    unsigned char *data=fetch(n.file,n.size,&size);
    int good=size==n.size&&is(data,size,n.hash),written=good&&write_program(me,data,size);
    free(data);
    if(!written)return waits?READY:tell(good?BY_HAND:UNREACHED);
    swprintf_s(fresh,MAX_PATH,L"%ls.new",me);
    int64_t why=trial(fresh,n.number);
    if(why){
        DeleteFileW(fresh);
        if(why>0)refuse(n.number,why);
        return waits?READY:tell(why>0?REFUSED:UNREACHED);
    }
    if(!move_program(me)){DeleteFileW(fresh);return waits?READY:tell(BY_HAND);}
    mark(me,&ours);InterlockedExchange(&newer,n.number);return tell(READY);
}
static unsigned __stdcall looker(void *x){
    (void)x;SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    DWORD rest=GetEnvironmentVariableW(L"VAN_TEST_UPDATE",NULL,0)?100:4000;
    for(int first=1;;first=0){
        DWORD why=WaitForSingleObject(wake,rest);
        if(first)sweep();
        if(why==WAIT_TIMEOUT&&!automatic){rest=INFINITE;continue;}
        rest=look()==UNREACHED?30*60000:6*3600000;
    }
}
static void begin(Bytes p,size_t n){
    // Tests never go out to the real place. Some have one of their own.
    if(!GetEnvironmentVariableW(L"VAN_TEST_UPDATE",place,600)&&!testing&&!guest){wchar_t *s=wide(p,n);wcsncpy_s(place,600,s,_TRUNCATE);free(s);}
    if(!*place||checking)return;
    wake=CreateEventW(NULL,FALSE,FALSE,NULL);
    uintptr_t t=wake?_beginthreadex(NULL,0,looker,NULL,0,NULL):0;
    if(t)CloseHandle((HANDLE)t);
}
// Whatever lies in our place now. It waits until this copy is gone.
static void start_again(void){
    wchar_t me[MAX_PATH],line[MAX_PATH+4];PROCESS_INFORMATION p;
    STARTUPINFOW si={.cb=sizeof(si),.dwFlags=STARTF_USESHOWWINDOW,.wShowWindow=(WORD)(hidden?SW_HIDE:SW_SHOWNORMAL)};
    if(!own(me))return;
    swprintf_s(line,MAX_PATH+4,L"\"%ls\"",me);
    if(testing)SetEnvironmentVariableW(L"VAN_TEST_VERSION",NULL);       // that one says its own number
    if(!CreateProcessW(me,line,NULL,NULL,FALSE,0,NULL,NULL,&si,&p))return;
    AllowSetForegroundWindow(p.dwProcessId);
    CloseHandle(p.hThread);CloseHandle(p.hProcess);
}
// 0 says how it stands, and 1 the number of the newer version. 2 looks by itself from now on, 3 only when 4 asks for it.
// Both get the address of the note. 5 wants VẦN to open again after its end, and 6 is that end. 7 and 8 end a program
// that was started with /check: it runs here, or it does not.
int win_update(int what,Bytes p,size_t n){
    switch(what){
    case 0:return state;
    case 1:return newer;
    case 2:case 3:
        InterlockedExchange(&automatic,what==2);
        if(!wake)begin(p,n);else if(automatic)SetEvent(wake);
        return 0;
    case 4:if(wake)SetEvent(wake);else tell(UNREACHED);return 0;
    case 5:again=1;return 0;
    case 6:if(again)start_again();return 0;
    case 7:ExitProcess(0);
    case 8:ExitProcess(4);
    }
    return 0;
}
// First of all, before another copy can put a newer file into the place of this one.
void update_start(int number){
    wchar_t me[MAX_PATH];version=number;
    if(own(me))mark(me,&ours);
}
