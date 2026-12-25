// Files that VẦN writes for itself. A virus scanner may hold up every write of a program that it does not know yet, for
// as long as ten seconds. So a thread of its own does them, in the order they were asked for, and the window never waits
// for a disk. Only the end does, because everything has to be there.
#include "van.h"
#include <process.h>
#include <stdio.h>

enum { KINDS=6 };          // SONG_FILE and so on in native.blood
typedef struct Job { struct Job *next;wchar_t *path,*copy;int kind,once;DWORD size;unsigned char data[]; } Job;
static SRWLOCK lock=SRWLOCK_INIT;
static CONDITION_VARIABLE more=CONDITION_VARIABLE_INIT,done=CONDITION_VARIABLE_INIT;
static Job *first,**last=&first;
static int waiting[KINDS],failed[KINDS];

// The new file is complete on the disk before it takes the place of the old one, so a power cut cannot leave half of it.
int put_file(const wchar_t *path,const void *data,DWORD size){
    size_t room=wcslen(path)+5;DWORD n=0;
    wchar_t *fresh=malloc(room*sizeof(*fresh));if(!fresh)abort();
    swprintf_s(fresh,room,L"%ls.new",path);
    HANDLE f=CreateFileW(fresh,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    int ok=f!=INVALID_HANDLE_VALUE;
    if(ok){ok=WriteFile(f,data,size,&n,NULL)&&n==size&&FlushFileBuffers(f);CloseHandle(f);}
    // Whoever reads the old file right now is often gone a moment later.
    for(int i=0;ok&&!MoveFileExW(fresh,path,MOVEFILE_REPLACE_EXISTING);i++)if(i==3)ok=0;else Sleep(25);
    if(!ok)DeleteFileW(fresh);
    free(fresh);return ok;
}
static int carry_out(const Job *j){
    wchar_t slow[8];
    if(testing&&GetEnvironmentVariableW(L"VAN_TEST_SLOW",slow,8))Sleep(_wtoi(slow));      // a scanner that takes its time
    int copied=!j->copy||CopyFileW(j->path,j->copy,j->once);
    return j->size?put_file(j->path,j->data,j->size):copied;
}
static void work_off(int forever){
    AcquireSRWLockExclusive(&lock);
    for(;;){
        while(!first&&forever)SleepConditionVariableSRW(&more,&lock,INFINITE,0);
        Job *j=first;if(!j)break;
        ReleaseSRWLockExclusive(&lock);
        int ok=carry_out(j);
        AcquireSRWLockExclusive(&lock);
        first=j->next;if(!first)last=&first;
        waiting[j->kind]--;failed[j->kind]=!ok;
        WakeAllConditionVariable(&done);PostMessageW(root,WM_APP+6,0,0);
        free(j->path);free(j->copy);free(j);
    }
    ReleaseSRWLockExclusive(&lock);
}
static unsigned __stdcall writer(void *x){(void)x;work_off(1);return 0;}
// First the file at path is copied, if copy names a place. Then data takes its place, if there is any. once: a copy that
// is already there stays. KEPT comes when it has happened.
void win_keep(int kind,int once,Bytes path,size_t n,Bytes copy,size_t m,Bytes data,size_t size){
    static int thread;
    if(checking)return;            // a newer version that only shows that it runs
    Job *j=malloc(sizeof(*j)+size);if(!j)abort();
    j->next=NULL;j->kind=kind;j->once=once;j->path=wide(path,n);j->copy=m?wide(copy,m):NULL;j->size=(DWORD)size;
    if(size)memcpy(j->data,data,size);
    AcquireSRWLockExclusive(&lock);
    *last=j;last=&j->next;waiting[kind]++;
    ReleaseSRWLockExclusive(&lock);
    if(!thread){
        uintptr_t t=_beginthreadex(NULL,0,writer,NULL,0,NULL);
        if(!t){work_off(0);return;}
        CloseHandle((HANDLE)t);thread=1;
    }
    WakeConditionVariable(&more);
}
// 0: everything of this kind is on the disk. 1: it is under way. 2: the last one failed. Kind -1 stands for all of them.
// Waits for the end at most that many milliseconds.
int win_kept(int kind,int wait){
    double end=now_ms()+wait;
    AcquireSRWLockExclusive(&lock);
    for(;;){
        int busy=0,bad=0;
        for(int i=0;i<KINDS;i++)if(kind<0||kind==i){busy+=waiting[i];bad|=failed[i];}
        double left=end-now_ms();
        if(!busy||left<=0){ReleaseSRWLockExclusive(&lock);return busy?1:bad?2:0;}
        SleepConditionVariableSRW(&done,&lock,(DWORD)left+1,0);
    }
}
