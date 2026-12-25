// A home on this computer. VẦN is one file that runs from anywhere. When somebody asks for it, it copies itself to
// where programs live, puts icons on the desktop and in the Start menu, and appears among the installed apps, so
// that Windows can remove it. Nothing here needs an administrator. The songs are somewhere else and always stay.
// The second half keeps a file about what went wrong.
#include "van.h"
#include <initguid.h>
#include <shellapi.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <stdio.h>

// ---- Places ----------------------------------------------------------------
enum { PROGRAMS, DESKTOP, START_MENU };
static int place(int which,wchar_t *out){
    static const wchar_t *const trial[]={L"Programs",L"Desktop",L"Start"};
    if(testing){                               // tests get three folders of their own
        wchar_t at[MAX_PATH];
        if(!GetEnvironmentVariableW(L"VAN_TEST_SAVE",at,MAX_PATH))return 0;
        swprintf_s(out,MAX_PATH,L"%ls\\%ls",at,trial[which]);CreateDirectoryW(out,NULL);
        return 1;
    }
    wchar_t *found=NULL;
    const KNOWNFOLDERID *id=which==PROGRAMS?&FOLDERID_UserProgramFiles:which==DESKTOP?&FOLDERID_Desktop:&FOLDERID_Programs;
    int ok=SUCCEEDED(SHGetKnownFolderPath(id,KF_FLAG_CREATE,NULL,&found))&&wcslen(found)<MAX_PATH-32;
    if(ok)wcscpy_s(out,MAX_PATH,found);
    CoTaskMemFree(found);return ok;
}
static int home(wchar_t *folder,wchar_t *exe){
    if(!place(PROGRAMS,folder))return 0;
    wcscat_s(folder,MAX_PATH,L"\\VAN");
    swprintf_s(exe,MAX_PATH,L"%ls\\Van.exe",folder);return 1;
}
static int icon_file(int which,wchar_t *out){
    if(!place(which,out))return 0;
    wcscat_s(out,MAX_PATH,L"\\VẦN.lnk");return 1;
}
// Where Windows looks for installed apps. Tests use a key that is named after their folder.
static const wchar_t *entry(void){
    static wchar_t key[MAX_PATH];
    if(!testing)return L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\VAN";
    wchar_t at[MAX_PATH]=L"";GetEnvironmentVariableW(L"VAN_TEST_SAVE",at,MAX_PATH);
    const wchar_t *name=wcsrchr(at,L'\\');
    swprintf_s(key,MAX_PATH,L"Software\\VanBloodQA\\%ls",name?name+1:L"x");return key;
}
static int listed(void){
    DWORD number=0,size=sizeof(number);
    return RegGetValueW(HKEY_CURRENT_USER,entry(),L"Number",RRF_RT_REG_DWORD,NULL,&number,&size)?0:(int)number;
}

// ---- Moving in and out -----------------------------------------------------
// Everything in a file, or NULL. A program that runs can be read like any other.
unsigned char *whole_file(const wchar_t *from,DWORD *size){
    HANDLE f=CreateFileW(from,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
    if(f==INVALID_HANDLE_VALUE)return NULL;
    DWORD n=0;*size=GetFileSize(f,NULL);
    unsigned char *data=*size&&*size!=INVALID_FILE_SIZE?malloc(*size):NULL;
    if(data&&(!ReadFile(f,data,*size,&n,NULL)||n!=*size)){free(data);data=NULL;}
    CloseHandle(f);return data;
}
// A program that is to take the place of another one waits beside it, out of sight.
int write_program(const wchar_t *to,const void *data,DWORD size){
    wchar_t fresh[MAX_PATH];DWORD n=0;
    swprintf_s(fresh,MAX_PATH,L"%ls.new",to);
    HANDLE out=CreateFileW(fresh,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_HIDDEN,NULL);
    if(out==INVALID_HANDLE_VALUE)return 0;
    int ok=WriteFile(out,data,size,&n,NULL)&&n==size&&FlushFileBuffers(out);
    CloseHandle(out);
    if(!ok)DeleteFileW(fresh);
    return ok;
}
// A virus scanner that looks at a new file is gone a moment later.
static int move(const wchar_t *from,const wchar_t *to){
    for(int i=0;!MoveFileExW(from,to,MOVEFILE_REPLACE_EXISTING);i++)if(i==50)return 0;else Sleep(60);
    return 1;
}
// Then it moves in. Windows does not overwrite a program that runs, but it lets go of its name: that one steps aside,
// and the next start clears it away.
int move_program(const wchar_t *to){
    wchar_t fresh[MAX_PATH],old[MAX_PATH];
    swprintf_s(fresh,MAX_PATH,L"%ls.new",to);swprintf_s(old,MAX_PATH,L"%ls.old",to);
    SetFileAttributesW(fresh,FILE_ATTRIBUTE_NORMAL);
    if(MoveFileExW(fresh,to,MOVEFILE_REPLACE_EXISTING))return 1;
    // There must be no time without a program in this place. So nobody may be reading the new one any more.
    HANDLE f=INVALID_HANDLE_VALUE;
    for(int i=0;i<50&&f==INVALID_HANDLE_VALUE;i++){f=CreateFileW(fresh,DELETE,0,NULL,OPEN_EXISTING,0,NULL);if(f==INVALID_HANDLE_VALUE)Sleep(60);}
    if(f==INVALID_HANDLE_VALUE)return 0;
    CloseHandle(f);DeleteFileW(old);
    if(!MoveFileExW(to,old,MOVEFILE_REPLACE_EXISTING))return 0;
    if(!MoveFileExW(fresh,to,0)&&!move(fresh,to)){move(old,to);return 0;}
    SetFileAttributesW(old,FILE_ATTRIBUTE_HIDDEN);
    return 1;
}
static int copy_self(const wchar_t *from,const wchar_t *to){
    DWORD size=0;unsigned char *data=whole_file(from,&size);
    int ok=data&&write_program(to,data,size)&&move_program(to);
    free(data);return ok;
}
static int shortcut(int which,const wchar_t *folder,const wchar_t *exe){
    wchar_t file[MAX_PATH];IShellLinkW *link=NULL;IPersistFile *keep=NULL;int ok=0;
    if(!icon_file(which,file)||FAILED(CoCreateInstance(&CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,&IID_IShellLinkW,(void**)&link)))return 0;
    IShellLinkW_SetPath(link,exe);IShellLinkW_SetWorkingDirectory(link,folder);
    IShellLinkW_SetDescription(link,L"Viết lời, tìm vần, thu thử ngay trên beat");
    if(SUCCEEDED(IShellLinkW_QueryInterface(link,&IID_IPersistFile,(void**)&keep))){
        ok=SUCCEEDED(IPersistFile_Save(keep,file,TRUE));IPersistFile_Release(keep);
    }
    IShellLinkW_Release(link);
    if(ok)SHChangeNotify(SHCNE_CREATE,SHCNF_PATHW,file,NULL);
    return ok;
}
static void say(HKEY key,const wchar_t *name,const wchar_t *value){
    RegSetValueExW(key,name,0,REG_SZ,(const BYTE*)value,(DWORD)((wcslen(value)+1)*sizeof(*value)));
}
static int enlist(const wchar_t *folder,const wchar_t *exe,int number){
    HKEY key;wchar_t s[MAX_PATH+16];DWORD one=1,n=(DWORD)number,size=0;WIN32_FILE_ATTRIBUTE_DATA info;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,entry(),0,NULL,0,KEY_SET_VALUE,NULL,&key,NULL))return 0;
    say(key,L"DisplayName",L"VẦN");say(key,L"DisplayIcon",exe);say(key,L"InstallLocation",folder);
    swprintf_s(s,MAX_PATH+16,L"%d.%d.%d",number/10000,number/100%100,number%100);say(key,L"DisplayVersion",s);
    swprintf_s(s,MAX_PATH+16,L"\"%ls\" /remove",exe);say(key,L"UninstallString",s);
    if(GetFileAttributesExW(exe,GetFileExInfoStandard,&info))size=info.nFileSizeLow/1024;
    RegSetValueExW(key,L"EstimatedSize",0,REG_DWORD,(const BYTE*)&size,sizeof(size));
    RegSetValueExW(key,L"NoModify",0,REG_DWORD,(const BYTE*)&one,sizeof(one));
    RegSetValueExW(key,L"NoRepair",0,REG_DWORD,(const BYTE*)&one,sizeof(one));
    int ok=!RegSetValueExW(key,L"Number",0,REG_DWORD,(const BYTE*)&n,sizeof(n));
    RegCloseKey(key);return ok;
}
static int move_in(int number,int icons){
    wchar_t me[MAX_PATH],folder[MAX_PATH],exe[MAX_PATH];
    if(!GetModuleFileNameW(NULL,me,MAX_PATH)||!home(folder,exe))return 0;
    CreateDirectoryW(folder,NULL);
    if(_wcsicmp(me,exe)&&!copy_self(me,exe))return 0;
    if(!enlist(folder,exe,number))return 0;
    // One icon is enough to find the way back.
    return !icons||shortcut(START_MENU,folder,exe)+shortcut(DESKTOP,folder,exe)>0;
}
static int move_out(void){
    wchar_t folder[MAX_PATH],exe[MAX_PATH],s[MAX_PATH],temp[MAX_PATH-40];
    if(!home(folder,exe))return 0;
    for(int i=DESKTOP;i<=START_MENU;i++)if(icon_file(i,s)&&DeleteFileW(s))SHChangeNotify(SHCNE_DELETE,SHCNF_PATHW,s,NULL);
    // This very file may be the one that has to go. A running program can only be moved, so it ends among the
    // temporary files, which Windows clears.
    if(!DeleteFileW(exe)&&GetFileAttributesW(exe)!=INVALID_FILE_ATTRIBUTES&&GetTempPathW(MAX_PATH-40,temp)){
        swprintf_s(s,MAX_PATH,L"%lsVan-%llu.exe",temp,GetTickCount64());
        MoveFileExW(exe,s,MOVEFILE_REPLACE_EXISTING);SetCurrentDirectoryW(temp);
    }
    swprintf_s(s,MAX_PATH,L"%ls.old",exe);DeleteFileW(s);
    swprintf_s(s,MAX_PATH,L"%ls.new",exe);DeleteFileW(s);
    RemoveDirectoryW(folder);RegDeleteTreeW(HKEY_CURRENT_USER,entry());
    return GetFileAttributesW(exe)==INVALID_FILE_ATTRIBUTES;
}
static int mine,stumbled,settled;
// A virus scanner may look at the new file for a long time, so this happens beside the window.
static DWORD WINAPI mover(void *icons){
    if(FAILED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED)))return 0;
    int ok=move_in(mine,icons!=NULL);
    if(icons){settled=ok;PostMessageW(root,WM_APP+5,0,0);}
    CoUninitialize();return 0;
}
static void start_mover(int icons){
    HANDLE t=CreateThread(NULL,0,mover,icons?&mine:NULL,0,NULL);
    if(t)CloseHandle(t);
}
// 0 asks whether VẦN has a home here, 1 moves in and sends SETTLED, 2 moves out, 3 asks whether it ended badly
// the last time, and 4 whether moving in worked.
int win_home(int what){
    if(what==1){start_mover(1);return 1;}
    return what==0?listed()>0:what==2?move_out():what==3?stumbled:settled;
}
// Somebody who opens a newer VẦN gets it behind the icons as well.
void home_start(int number){
    mine=number;
    wchar_t folder[MAX_PATH],exe[MAX_PATH],old[MAX_PATH];int there=listed();
    if(!there||!home(folder,exe))return;
    swprintf_s(old,MAX_PATH,L"%ls.old",exe);DeleteFileW(old);
    if(there<number)start_mover(0);
}
// Whether VẦN was started with this word: /remove from the settings of Windows, or /check and a number from update.c.
int asked_for(const wchar_t *what,int *number){
    int n=0,yes=0;wchar_t **s=CommandLineToArgvW(GetCommandLineW(),&n);
    if(s){yes=n==(number?3:2)&&!wcscmp(s[1],what);if(yes&&number)*number=_wtoi(s[2]);LocalFree(s);}
    return yes;
}

// ---- What went wrong -------------------------------------------------------
// A window program has nowhere to complain, so loi.txt takes what the Blood runtime writes about an error, or the
// handler below. The next start keeps it as loi-truoc.txt and offers it, to be sent to whoever works on VẦN.
static HANDLE report=INVALID_HANDLE_VALUE;
static void note(const char *s){DWORD n;WriteFile(report,s,(DWORD)strlen(s),&n,NULL);}
static LONG WINAPI crashed(EXCEPTION_POINTERS *e){
    static LONG once;char s[160];void *at[24];
    if(InterlockedExchange(&once,1))return EXCEPTION_EXECUTE_HANDLER;
    char *base=(char*)GetModuleHandleW(NULL);
    sprintf_s(s,160,"crash %08lx at Van.exe%+lld\r\n",e->ExceptionRecord->ExceptionCode,(long long)((char*)e->ExceptionRecord->ExceptionAddress-base));note(s);
    for(int i=0,n=CaptureStackBackTrace(0,24,at,NULL);i<n;i++){sprintf_s(s,160,"  #%d Van.exe%+lld\r\n",i,(long long)((char*)at[i]-base));note(s);}
    FlushFileBuffers(report);return EXCEPTION_EXECUTE_HANDLER;
}
void watch_errors(int number){
    if(testing&&!GetEnvironmentVariableW(L"VAN_TEST_LOG",NULL,0))return;      // tests read the errors themselves
    wchar_t base[MAX_PATH-40],file[MAX_PATH],kept[MAX_PATH];char s[4096];DWORD n=0;SYSTEMTIME t;
    if(!GetEnvironmentVariableW(L"LOCALAPPDATA",base,MAX_PATH-40))return;
    swprintf_s(file,MAX_PATH,L"%ls\\VanBlood",base);CreateDirectoryW(file,NULL);
    swprintf_s(kept,MAX_PATH,L"%ls\\loi-truoc.txt",file);wcscat_s(file,MAX_PATH,L"\\loi.txt");
    // The first line is always there. Anything below it is an error.
    HANDLE h=CreateFileW(file,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
    if(h!=INVALID_HANDLE_VALUE){
        if(ReadFile(h,s,sizeof(s)-1,&n,NULL)){s[n]=0;char *line=strchr(s,'\n');stumbled=line&&line[1];}
        CloseHandle(h);
    }
    if(stumbled)CopyFileW(file,kept,FALSE);
    report=CreateFileW(file,GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(report==INVALID_HANDLE_VALUE)return;
    HKEY k;DWORD size;char name[32]="?";GetLocalTime(&t);
    if(!RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",0,KEY_READ,&k)){
        size=sizeof(name)-1;RegQueryValueExA(k,"CurrentBuild",NULL,NULL,(BYTE*)name,&size);RegCloseKey(k);
    }
    sprintf_s(s,sizeof(s),"VAN %d.%d.%d, %04d-%02d-%02d %02d:%02d, Windows %s, %u%%\r\n",number/10000,number/100%100,number%100,t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,name,dpi*100/96);
    note(s);SetStdHandle(STD_ERROR_HANDLE,report);SetUnhandledExceptionFilter(crashed);
}
