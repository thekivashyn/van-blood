"""Somebody who just got VẦN, played three times at once, and somebody who has the version before this one.

  python -X utf8 firstrun.py [Van.exe] [older Van.exe]

Unlike qa.py this starts the program as people do, without its test mode, but on a desktop that nobody sees. The file is
new to Windows every time, because a virus scanner holds up a program that it does not know. There is no data yet: a code,
a few words, a beat, and the end. The fourth one goes on writing while the new version comes in from a shop on this
computer. Songs, programs and icons of this computer stay out of it. Takes about 15 seconds."""
import os,sys,time,json,shutil,ctypes,secrets,tempfile,threading,traceback
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import qa,updates
from qa import g,c,u,ui,Image,win32process
import win32service
ntdll,kernel=ctypes.windll.ntdll,ctypes.windll.kernel32; NAME='VanFirstRun'
SILENT=1.5             # seconds that the window may take for an answer. Loading the words needs almost half a second
GOLD=(0x3a,0x32,0x20)  # around the button of a newer version, see GOLD_DIM

class Real:
    """VẦN as it really starts, in a folder of its own."""
    def __init__(s,program,desk,**env):
        desk.SetThreadDesktop(); s.desk=desk; s.dir=Path(tempfile.mkdtemp(prefix='run-',dir=qa.data)); s.exe=s.dir/'Van.exe'; s.exe.write_bytes(program); s.base=s.dir/'VanBlood'; s.out=[]; s.silent=[]; s.ping=None; s.p=None
        # VAN_TEST_MANY: other copies on this computer go on, and the installed one stays as it is.
        s.env={**os.environ,'LOCALAPPDATA':str(s.dir),'VAN_TEST_MANY':'1',**env}; s.env.pop('VAN_TEST_PROFILE',None)
    def say(s,x): s.out.append(x)
    def start(s):
        si=win32process.STARTUPINFO(); si.lpDesktop='WinSta0\\'+NAME; t0=time.perf_counter()
        h,t,pid,_=win32process.CreateProcess(str(s.exe),None,None,None,False,0x400,{a:str(b) for a,b in s.env.items()},str(s.dir),si); t.Close(); h.Close()
        s.p=qa.Found(pid); s.w=s.until(lambda:s.windows('VanBloodWindow'),'the window')[0]; return time.perf_counter()-t0
    def windows(s,kind,pid=None):
        found=[]
        def see(w,_):
            try:
                if g.GetClassName(w)==kind and win32process.GetWindowThreadProcessId(w)[1]==(pid or s.p.pid) and g.IsWindowVisible(w): found.append(w)
            except Exception: pass          # it closed meanwhile
            return True
        g.EnumDesktopWindows(0,see,None); return found
    def until(s,look,what,most=30):
        end=time.perf_counter()+most
        while time.perf_counter()<end:
            r=look()
            if r: return r
            if s.p.poll() is not None: raise AssertionError(f'the program ended with {s.p.poll()} while waiting for {what}')
            time.sleep(.01)
        raise AssertionError('waited in vain for '+what)
    def songs(s):
        try: return (s.base/'sessions.json').read_text(encoding='utf-8')
        except OSError: return ''
    def field(s): return g.GetDlgItem(s.w,72)
    def writing(s): return g.IsWindowVisible(s.field())          # and not behind the question for a code
    def watch(s,on=True):
        """From now on somebody looks whether the window answers."""
        if s.ping: s.stop=True; s.ping.join(); s.ping=None
        if not on: return
        def ping(w=s.w):
            s.desk.SetThreadDesktop(); r=ctypes.c_size_t()
            while not s.stop:
                t=time.perf_counter(); u.SendMessageTimeoutW(w,0,0,0,0,15000,ctypes.byref(r)); x=time.perf_counter()-t
                if x>.1: s.silent.append(x)
                time.sleep(.01)
        s.stop=False; s.ping=threading.Thread(target=ping); s.ping.start()
    def enter(s,code):
        for ch in code: g.PostMessage(s.w,c.WM_CHAR,ord(ch),1); time.sleep(.02)
        t=time.perf_counter(); s.until(lambda:(s.base/'license.json').exists(),'the license'); s.until(s.writing,'the songs'); s.until(lambda:s.windows('VanPopup'),'the first message'); s.say(f'open {time.perf_counter()-t:.1f}s after the code')
    def write(s,text):
        n=g.SendMessage(s.field(),c.WM_GETTEXTLENGTH,0,0); g.SendMessage(s.field(),c.EM_SETSEL,n,n)
        for ch in text: g.PostMessage(s.field(),c.WM_CHAR,ord(ch),1); time.sleep(.03)
    def picture(s):
        l,t,w,h=g.GetClientRect(s.w); handle=g.GetDC(s.w); src=ui.CreateDCFromHandle(handle); to=src.CreateCompatibleDC(); bmp=ui.CreateBitmap(); bmp.CreateCompatibleBitmap(src,w,h); to.SelectObject(bmp); u.PrintWindow(s.w,to.GetSafeHdc(),1)
        try: return Image.frombuffer('RGB',(w,h),bmp.GetBitmapBits(True),'raw','BGRX',0,1)
        finally: to.DeleteDC(); g.DeleteObject(bmp.GetHandle()); g.ReleaseDC(s.w,handle)
    def gold(s):
        """The middle of the golden button at the top, or None."""
        p=s.picture(); k=u.GetDpiForWindow(s.w)/96; y=round(14*k); row=[x for x in range(p.width//3,p.width) if all(abs(a-b)<10 for a,b in zip(p.getpixel((x,y)),GOLD))]
        return ((row[0]+row[-1])//2,round(28*k)) if len(row)>60*k else None
    def click(s,at):
        for m,b in ((c.WM_MOUSEMOVE,0),(c.WM_LBUTTONDOWN,1),(c.WM_LBUTTONUP,0)): g.PostMessage(s.w,m,b,at[1]<<16|at[0])
    def follow(s):
        """The old program ends, and the next one opens."""
        old=s.p; found=[]
        def see(w,_):
            try:
                pid=win32process.GetWindowThreadProcessId(w)[1]
                if g.GetClassName(w)=='VanBloodWindow' and pid!=old.pid and g.IsWindowVisible(w):
                    p=qa.Found(pid)
                    if p.file()==s.exe: found.append((p,w))
            except Exception: pass
            return True
        end=time.perf_counter()+30
        while not found:
            if time.perf_counter()>end: raise AssertionError('VẦN did not open again')
            g.EnumDesktopWindows(0,see,None); time.sleep(.01)
        assert old.wait(5)==0; s.p,s.w=found[0]
    def version(s): return u.SendMessageW(s.w,c.WM_APP+3,0,0)
    def close(s):
        t=time.perf_counter(); g.PostMessage(s.w,c.WM_CLOSE,0,0)
        while g.IsWindow(s.w) and g.IsWindowVisible(s.w) and time.perf_counter()-t<30: time.sleep(.01)
        gone=time.perf_counter()-t; s.watch(False); assert s.p.wait(25)==0,f'ended with {s.p.poll()}'; s.say(f'gone after {gone:.1f}s'); return gone
    def errors(s): return (s.base/'loi.txt').read_text(encoding='utf-8',errors='replace').split('\n',1)[1]
    def end(s):
        s.watch(False)
        if s.p and s.p.poll() is None: s.p.kill(); s.p.wait(5)
        time.sleep(.1); shutil.rmtree(s.dir,ignore_errors=True)

def newcomer(k,program,desk,code):
    a=Real(program+secrets.token_bytes(64),desk,VAN_TEST_UPDATE='http://127.0.0.1:9/')          # nobody answers there
    try:
        a.say(f'in view after {a.start():.2f}s'); a.watch(); time.sleep(.4); a.enter(code); a.write(' và tôi vẫn ở đây')
        t=time.perf_counter(); a.until(lambda:'vẫn ở đây' in a.songs(),'the words on the disk'); a.say(f'words on the disk after {time.perf_counter()-t:.1f}s')
        if k==0:       # the computer hangs for longer than the message stays
            a.watch(False); p=ctypes.c_void_p(kernel.OpenProcess(0x800,False,a.p.pid)); ntdll.NtSuspendProcess(p); time.sleep(7); ntdll.NtResumeProcess(p); kernel.CloseHandle(p); time.sleep(1); assert a.windows('VanPopup'),'the message did not outlast a computer that hangs'; a.watch()
        else: a.until(lambda:not a.windows('VanPopup'),'the end of the message',12)
        beat=a.dir/'Beat của tôi.wav'; beat.write_bytes(qa.TRACK); t=time.perf_counter(); qa.drop_file(a,beat); a.until(lambda:'Beat của tôi' in a.songs(),'the beat'); a.say(f'beat after {time.perf_counter()-t:.1f}s')
        time.sleep(.5); gone=a.close(); worst=max(a.silent,default=0); a.say(f'longest silence {worst:.1f}s'); assert worst<SILENT and gone<SILENT,'the window stood still'; assert not a.errors(),a.errors()
        return True,a.out
    except Exception: return False,a.out+[traceback.format_exc()]
    finally: a.end()
def owner(program,older,desk,code):
    """Has the older version and writes while this one comes."""
    shop=updates.Shop(); new=program+secrets.token_bytes(64); v=updates.version_of(program); shop.offer(v,new); a=Real(older+secrets.token_bytes(64),desk,VAN_TEST_UPDATE=shop.url+'/latest.txt'); t=time.perf_counter()
    try:
        a.start(); a.watch(); before=a.version(); a.enter(code); a.write(' và tôi vẫn ở đây'); a.until(lambda:a.exe.read_bytes()==new,'the new version on the disk',60); a.say(f'{v} takes the place of {before} after {time.perf_counter()-t:.1f}s'); at=a.until(a.gold,'the button'); a.watch(False)
        a.write('!'); t=time.perf_counter(); a.click(at); a.follow(); a.say(f'opens {time.perf_counter()-t:.1f}s after the click'); a.watch(); assert a.version()==updates.number(v)
        a.until(a.writing,'the songs, without a question for the code'); a.until(lambda:'vẫn ở đây!' in a.songs(),'the words'); a.write('?'); a.until(lambda:'vẫn ở đây!?' in a.songs(),'more words'); a.until(lambda:not list(a.dir.glob('Van.exe?*')),'the end of the old file'); assert not a.gold()
        time.sleep(.3); a.close(); worst=max(a.silent,default=0); a.say(f'longest silence {worst:.1f}s'); assert worst<SILENT,'the window stood still'; assert not a.errors(),a.errors()
        return True,a.out
    except Exception: return False,a.out+[f'asked for {shop.asked}',traceback.format_exc()]
    finally: a.end(); shop.close()
if __name__=='__main__':
    program=Path(sys.argv[1] if len(sys.argv)>1 else qa.base/'Van.exe').read_bytes(); older=Path(sys.argv[2]) if len(sys.argv)>2 else updates.before(updates.version_of(program))
    _,good,_,_=qa.kept_codes(); qa.data.mkdir(exist_ok=True); desk=win32service.CreateDesktop(NAME,0,0x10000000,None)
    with ThreadPoolExecutor(4) as pool:
        people=[pool.submit(newcomer,k,program,desk,good[k%2]) for k in range(3)]
        if older: people.append(pool.submit(owner,program,older.read_bytes(),desk,good[0]))
        all_=[x.result() for x in people]
    for ok,out in all_: print('ok    ' if ok else 'FAILED',', '.join(out))
    if not older: print('There is no older version here that can update itself.')
    print(f'{sum(ok for ok,_ in all_)} of {len(all_)} people could start'); sys.exit(not all(ok for ok,_ in all_))
