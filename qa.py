"""Tests the real program through hidden windows: python qa.py [Van.exe] [part of a test name ...]
Every test starts a copy of its own with a data folder of its own, and several run side by side.
Nothing appears on the desktop, nothing sounds, and neither the clipboard, the microphone nor
real songs are touched. A test that fails leaves its folder and a picture in qa-data."""
import os,sys,ctypes,datetime,socket,urllib.error,winreg,subprocess,time,json,tempfile,shutil,wave,array,math,threading,unicodedata,io
from concurrent.futures import ThreadPoolExecutor
from collections import defaultdict
from pathlib import Path
base=Path(__file__).resolve().parent
py=base/'.tools/py'
sys.path[:0]=[str(py/p) for p in ['','win32','win32/lib','pythonwin']]
os.add_dll_directory(str(py/'pywin32_system32'))
import win32gui as g, win32con as c, win32ui as ui, win32process, win32api
from PIL import Image
u=ctypes.windll.user32
u.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
u.SendMessageW.restype=ctypes.c_longlong
u.SendMessageW.argtypes=[ctypes.c_void_p,ctypes.c_uint,ctypes.c_ulonglong,ctypes.c_longlong]
import codes,updates
TITLE,LYRICS,BEAT,SEARCH,FILTER,NOTES=range(6)
# The numbers of events and buttons come from the program itself.
ID={}
for line in (base/'van/ids.blood').read_text(encoding='utf-8').splitlines():
    if line.startswith('const '): ID[line[6:line.index(':')]]=int(line.split('=')[1].split('//')[0])
data=base/'qa-data'
keyboard=threading.Lock()          # tests that hold Ctrl, Shift or Alt take turns
UP=0xC0000001-(1<<32)

class App:
    def __init__(s,exe,songs=None,files=(),size=(1360,850),env=None,note=False,home=None):
        """home: the folder of another copy, to go on with its songs."""
        data.mkdir(exist_ok=True)
        s.exe=str(exe); s.tmp=home or Path(tempfile.mkdtemp(prefix='run-',dir=data)); s.base=s.tmp/'VanBlood'; s.store=s.base/'sessions.json'
        s.size=size; s.env=env or {}; s.base.mkdir(exist_ok=True); s.p=None; s.slow=[]; made.setdefault(threading.get_ident(),[]).append(s)
        for name,content in files: (s.base/name).write_bytes(content)
        if songs is not None: s.store.write_text(songs if isinstance(songs,str) else json.dumps(songs,ensure_ascii=False),encoding='utf-8')
        s.launch(note)
    def windows(s,kind):
        out=[]
        def see(h,_):
            try:
                if g.GetClassName(h)==kind and win32process.GetWindowThreadProcessId(h)[1]==s.p.pid: out.append(h)
            except Exception: pass         # it closed meanwhile
            return True
        g.EnumWindows(see,None); return out
    def launch(s,note=False):
        """note: the program has something to say before it shows its window."""
        si=subprocess.STARTUPINFO(); si.dwFlags=subprocess.STARTF_USESHOWWINDOW; si.wShowWindow=0
        s.p=subprocess.Popen([s.exe],startupinfo=si,stdout=subprocess.PIPE,stderr=subprocess.PIPE,creationflags=0x08000000,
            env={k:v for k,v in {**os.environ,'LOCALAPPDATA':str(s.tmp),'VAN_TEST_PROFILE':'1','VAN_TEST_MANY':'1','VAN_TEST_MIC':'1','VAN_TEST_SAVE':str(s.tmp),**s.env}.items() if v is not None})
        s.w=s.wait(lambda:s.windows('VanBloodQA'+s.env.get('VAN_TEST_PROFILE','')),'a window')[0]
        if note: g.PostMessage(s.wait(lambda:s.windows('VanPopup'),'a note')[0],c.WM_KEYDOWN,c.VK_RETURN,1)
        s.wait(lambda:g.GetWindowRect(s.w)[0]==-12000,'a place off the desktop')
        w=g.GetWindowRect(s.w); r=g.GetClientRect(s.w); size=s.size or (r[2],r[3])
        g.SetWindowPos(s.w,0,0,0,size[0]+w[2]-w[0]-r[2],size[1]+w[3]-w[1]-r[3],c.SWP_NOACTIVATE|c.SWP_SHOWWINDOW|c.SWP_NOMOVE|c.SWP_NOZORDER|(0 if s.size else c.SWP_NOSIZE))
        s.wait(lambda:s.spot('SIDEBAR') and s.store.exists() or s.asks(),'the first picture'); time.sleep(.15)
    def asks(s): return s.spot('CELLS') is not None        # for a code
    def alive(s):
        if s.p.poll() is not None: raise AssertionError(f'the program ended with {s.p.returncode}: '+s.p.communicate()[1].decode('utf-8','replace')[-1500:])
    def wait(s,look,what,most=15):
        start=time.time(); end=start+most
        while True:
            s.alive(); out=look()
            if out:
                if time.time()-start>3: s.slow.append(f'{time.time()-start:.1f}s for {what}')
                return out
            if time.time()>end: raise AssertionError('waited in vain for '+what)
            time.sleep(.03)
    # ---- Looking
    def ask(s,key): return u.SendMessageW(s.w,c.WM_APP+2,key,0)      # see win_metric; 0 position, 1 field
    def number(s,id): return id if isinstance(id,int) else ID[id]
    def spot(s,id,add=0,h=None):
        """left, top, right, bottom of a button in the window, or None."""
        v=u.SendMessageW(h or s.w,c.WM_APP+1,s.number(id)+add,0)
        return [(v>>k)&0xffff for k in (0,16,32,48)] if v else None
    def field(s,i): return s.w if i==BEAT else g.GetDlgItem(s.w,71+i)
    def text(s,i):
        h=s.field(i); n=g.SendMessage(h,c.WM_GETTEXTLENGTH,0,0)+2; b=ctypes.create_unicode_buffer(n)
        u.SendMessageW(h,c.WM_GETTEXT,n,ctypes.addressof(b)); return b.value.replace('\r\n','\n').replace('\r','\n')
    def saved(s):
        """What the file says, None for what is not in it yet. Windows may keep it to itself for some seconds while it takes the place of the old one."""
        end=time.time()+10
        while True:
            try: return defaultdict(lambda:None,json.loads(s.store.read_text(encoding='utf-8')))
            except (ValueError,OSError):
                if time.time()>end: raise
                time.sleep(.03)
    def song(s): j=s.saved(); return j['songs'][j['current']]
    def until(s,look,what):
        """Wait until the saved file says so. look gets the open song."""
        def read():
            try: j=s.saved(); return look(j['songs'][j['current']])
            except (ValueError,OSError,KeyError): return False      # just being written, or not yet
        return s.wait(read,what+' in the saved file')
    def lyrics(s,want):
        try: s.until(lambda x:x['lyrics']==want,'the lyrics')
        except AssertionError as e: raise AssertionError(f'{e}\n   want {want!r}\n   have {s.song()["lyrics"]!r}') from None
    def playing(s): return s.ask(0)>=0
    def quiet(s): return s.ask(0)<0
    def has(s,i): return s.ask(1)==i
    def snap(s,name):
        l,t,w,h=g.GetClientRect(s.w); handle=g.GetDC(s.w); src=ui.CreateDCFromHandle(handle); to=src.CreateCompatibleDC()
        bmp=ui.CreateBitmap(); bmp.CreateCompatibleBitmap(src,w,h); to.SelectObject(bmp); u.PrintWindow(s.w,to.GetSafeHdc(),1)
        Image.frombuffer('RGB',(w,h),bmp.GetBitmapBits(True),'raw','BGRX',0,1).save(data/f'{name}.png')
        to.DeleteDC(); g.DeleteObject(bmp.GetHandle()); g.ReleaseDC(s.w,handle)
    # ---- Doing
    def at(s,x,y): return (round(y)&65535)<<16|(round(x)&65535)
    def press(s,x,y,h=None,right=False):
        down,up,k=(c.WM_RBUTTONDOWN,c.WM_RBUTTONUP,2) if right else (c.WM_LBUTTONDOWN,c.WM_LBUTTONUP,1)
        for m,w in ((c.WM_MOUSEMOVE,0),(down,k),(up,0)): g.PostMessage(h or s.w,m,w,s.at(x,y))
        time.sleep(.1)
    def click(s,id,add=0,right=False):
        """A button of the window. Those on headings belong to the text field."""
        r=s.wait(lambda:s.spot(id,add),f'button {id}+{add}'); x,y=(r[0]+r[2])/2,(r[1]+r[3])/2; h=s.w
        if ID['HEADS']<=s.number(id)+add<ID['TILES']:
            h=s.field(LYRICS); o=g.ScreenToClient(s.w,g.GetWindowRect(h)[:2]); x-=o[0]; y-=o[1]
        s.press(x,y,h,right)
    def choose(s,id,add=0):
        """A row of the open menu, or the button of a message."""
        def find():
            for h in s.windows('VanPopup'):
                r=s.spot(id,add,h)
                if r: return h,r
        h,r=s.wait(find,f'menu row {id}+{add}'); s.press((r[0]+r[2])/2,(r[1]+r[3])/2,h)
    def offers(s,id,add=0): return any(s.spot(id,add,h) for h in s.windows('VanPopup'))
    def answer(s,yes=True):
        h=s.wait(lambda:next((w for w in s.windows('VanPopup') if g.IsWindowVisible(w) and s.spot(0,0,w)),0),'a question')    # only its buttons have no number
        g.PostMessage(h,c.WM_KEYDOWN,c.VK_RETURN if yes else c.VK_ESCAPE,1)
        s.wait(lambda:g.IsWindowEnabled(s.w),'the end of the question')
    def drag(s,x,y,x2,y2=None):
        y2=y if y2 is None else y2; g.PostMessage(s.w,c.WM_LBUTTONDOWN,1,s.at(x,y)); time.sleep(.05)
        for k in range(1,6): g.PostMessage(s.w,c.WM_MOUSEMOVE,1,s.at(x+(x2-x)*k/5,y+(y2-y)*k/5)); time.sleep(.02)
        g.PostMessage(s.w,c.WM_LBUTTONUP,0,s.at(x2,y2)); time.sleep(.1)
    def key(s,vk,i=LYRICS,ctrl=0,shift=0,alt=0):
        h=s.field(i); vk=ord(vk) if isinstance(vk,str) else vk; done=s.ask(20)
        if not(ctrl or shift or alt):
            g.PostMessage(h,c.WM_KEYDOWN,vk,1); g.PostMessage(h,c.WM_KEYUP,vk,UP); s.wait(lambda:s.ask(20)!=done,'the key'); time.sleep(.03); return
        with keyboard:
            me=win32api.GetCurrentThreadId(); it=win32process.GetWindowThreadProcessId(s.w)[0]; u.AttachThreadInput(me,it,True)
            held=(ctypes.c_ubyte*256)()
            for on,k in ((ctrl,17),(shift,16),(alt,18)): held[k]=0x80 if on else 0
            u.SetKeyboardState(held)
            try:
                g.PostMessage(h,c.WM_SYSKEYDOWN if alt else c.WM_KEYDOWN,vk,1|(1<<29 if alt else 0)); g.PostMessage(h,c.WM_SYSKEYUP if alt else c.WM_KEYUP,vk,UP)
                s.wait(lambda:s.ask(20)!=done,'the key')
            finally: u.SetKeyboardState((ctypes.c_ubyte*256)()); u.AttachThreadInput(me,it,False)
        time.sleep(.03)
    def type(s,text,i=LYRICS):
        for ch in text:
            if ch=='\n' and i==LYRICS: g.PostMessage(s.field(i),c.WM_KEYDOWN,13,1)
            else: g.PostMessage(s.field(i),c.WM_CHAR,13 if ch=='\n' else ord(ch),1)
        time.sleep(.1)
    def telex(s,text,i=LYRICS):
        """What a Vietnamese keyboard program sends: plain letters first, then backspaces and the letters with their marks."""
        h=s.field(i)
        def put(x):
            for ch in x: g.PostMessage(h,c.WM_KEYDOWN,0xE7,1); g.PostMessage(h,c.WM_CHAR,ord(ch),1)      # a VK_PACKET
        def back():                # RichEdit deletes when the key goes down, a small field when its character arrives
            if i==LYRICS: g.PostMessage(h,c.WM_KEYDOWN,c.VK_BACK,1); g.PostMessage(h,c.WM_KEYUP,c.VK_BACK,UP)
            else: g.PostMessage(h,c.WM_CHAR,8,1)
        for word in text.split(' '):
            plain=''.join(x for x in unicodedata.normalize('NFD',word) if not unicodedata.combining(x)).replace('đ','d').replace('Đ','D')
            done=''
            for k in range(1,len(word)+1):
                put(plain[k-1]); done+=plain[k-1]; want=word[:k]; same=len(os.path.commonprefix([done,want]))
                for _ in range(len(done)-same): back()
                put(want[same:]); done=want
            put(' ')
        back(); time.sleep(.1)
    def caret(s,line,end=True):
        """To the end or the start of a line, counted from 0."""
        t=s.text(LYRICS).split('\n'); at=sum(len(x)+1 for x in t[:line])+(len(t[line]) if end else 0)
        g.SendMessage(s.field(LYRICS),c.EM_SETSEL,at,at); time.sleep(.15)
    def seek(s,ms):
        l,t,r,b=s.wait(lambda:s.spot('WAVE'),'the wave'); s.press(l+4+(r-l-8)*ms/24000,(t+b)/2)
    def plays(s,start,act):
        """act lets the beat play from there. It runs on while a busy computer looks."""
        t=time.perf_counter(); act(); at=s.wait(lambda:s.ask(0)+1,'the beat')-1; run=(time.perf_counter()-t)*1000
        assert start-80<=at<=start+run+250,f'plays from {at}, not {start}, after {run:.0f} ms'
    def close(s):
        s.alive(); g.PostMessage(s.w,c.WM_CLOSE,0,0); s.p.wait(20); out=s.p.communicate()
        assert s.p.returncode==0 and not out[1].strip(),(s.p.returncode,out[1][-800:])
    def again(s): s.close(); s.launch()
    def stop(s):
        if s.p and s.p.poll() is None: s.p.kill(); s.p.wait(5)
        if s.tmp in Path(s.exe).parents:           # a copy of its own may have started the next one
            for p in s.others(): p.kill(); p.wait(5)
    def others(s):
        """Programs that run from our file and that we did not start."""
        out={}
        def see(h,_):
            try:
                pid=win32process.GetWindowThreadProcessId(h)[1]
                if g.GetClassName(h).startswith('VanBloodQA') and pid!=s.p.pid:
                    p=Found(pid)
                    if p.file()==Path(s.exe): p.w=h; out[pid]=p
            except Exception: pass
            return True
        g.EnumWindows(see,None); return list(out.values())
    def follow(s):
        """The old program has started the new one, and ends."""
        s.p.wait(20); assert s.p.returncode==0,s.p.communicate()
        end=time.time()+20
        while not (new:=s.others()):
            if time.time()>end: raise AssertionError('VẦN did not open again')
            time.sleep(.03)
        s.p,s.w=new[0],new[0].w; s.wait(lambda:s.spot('SIDEBAR') or s.asks(),'the first picture of the new one'); time.sleep(.15)
class Found:
    """A program that somebody else started, with the words of subprocess."""
    def __init__(s,pid): s.pid=pid; s.h=win32api.OpenProcess(0x101401,False,pid)           # wait, ask and end
    def poll(s): r=win32process.GetExitCodeProcess(s.h); return None if r==259 else r
    def file(s): return Path(win32process.GetModuleFileNameEx(win32api.OpenProcess(0x410,False,s.pid),0))
    def wait(s,most=20):
        end=time.time()+most
        while s.poll() is None:
            if time.time()>end: raise subprocess.TimeoutExpired('VẦN',most)
            time.sleep(.02)
        return s.poll()
    returncode=property(poll)
    def kill(s): win32process.TerminateProcess(s.h,99)
    def communicate(s): return b'',b''
made={}                            # the programs that a test has started
def secret(test):
    """This one needs the folder codes, which only the owner of VẦN has."""
    test.secret=True; return test

def click_track(bpm=100,seconds=24,first=.3):
    """A plain drum pattern: a deep hit on every bar, a snare, hats in between."""
    rate=22050; pcm=array.array('h',[0]*int(rate*seconds)); beat=60/bpm; k=0
    while first+k*beat/2<seconds-.2:
        t=int((first+k*beat/2)*rate); q=k%8
        for i in range(int(rate*(.16 if q%2==0 else .03))):
            fade=math.exp(-i/rate*(18 if q in(0,5) else 40))
            if q in (0,5): v=26000*math.sin(2*math.pi*(55+60*math.exp(-i/rate*30))*i/rate)
            elif q in (2,6): v=15000*math.sin(i*12.9898*(1+i%7))+6000*math.sin(2*math.pi*190*i/rate)
            else: v=6000*math.sin(i*78.233*(1+i%5))
            if t+i<len(pcm): pcm[t+i]=max(-32000,min(32000,pcm[t+i]+int(v*fade)))
        k+=1
    f=io.BytesIO()
    with wave.open(f,'wb') as w: w.setparams((1,2,rate,0,'NONE','')); w.writeframes(pcm.tobytes())
    return f.getvalue()
TRACK=click_track()
SONG='[Verse 1]\nĐêm nay trời mưa\nAnh chờ em về chưa\n\n[Hook]\nPhố xa đèn vàng\nBước chân lang thang'
TIMES=[500,900,3000,-1,6000,6200,8000]
def library(lyrics=SONG,beat=False,more=(),**also):
    s={'name':'Bài thử','lyrics':lyrics,**also}
    if beat: s.update(file='beat.wav',track='Beat thử.wav',length=24000)
    return {'songs':[s,*more],'current':0,'version':7,'greeted':True,'zoom':100}
def with_beat(exe,lyrics=SONG,size=(1360,850),**also):
    a=App(exe,library(lyrics,True,**also),files=[('beat.wav',TRACK)],size=size); a.wait(lambda:a.spot('PLAY'),'the player')
    a.until(lambda x:x.get('bpm',0)>0,'the tempo'); return a
def ends(word,*sounds):
    """Whether a word ends in one of these sounds, whatever its tone."""
    s=unicodedata.normalize('NFD',word.lower()); s=unicodedata.normalize('NFC',''.join(x for x in s if x not in '\u0300\u0301\u0303\u0309\u0323'))
    return s.endswith(sounds)
def toneless(word): return not any(x in '\u0300\u0301\u0303\u0309\u0323' for x in unicodedata.normalize('NFD',word))
def near(x,y,most): return abs(x-y)<=most

# ---- The tests -------------------------------------------------------------
def test_first_start(exe):
    a=App(exe,size=None)
    j=a.saved(); assert j['version']==7 and '[Hook]' in j['songs'][0]['lyrics'],j
    a.wait(lambda:a.offers('HELP'),'a hint for somebody new'); a.choose('HELP'); a.wait(lambda:a.spot('BACK'),'the list of keys')
    a.key(27,BEAT); a.wait(lambda:not a.spot('BACK') and a.spot('SECTION_MENU'),'the way back')
    a.again(); time.sleep(.4)
    assert not a.offers('HELP') and not (a.base/'sessions-v6.json').exists(),'the hint appears only once'
    a.close()
def test_writing(exe):
    a=App(exe,library('Một dòng')); a.caret(0)
    a.type('\nHai dòng đường\nHook\nBa dòng'); a.lyrics('Một dòng\nHai dòng đường\nHook\nBa dòng')
    a.wait(lambda:a.spot('PARTS',1),'a chip for the typed heading')
    for _ in range(12): a.key('Z',ctrl=1)
    a.lyrics('Một dòng')
    for _ in range(12): a.key('Y',ctrl=1)
    a.lyrics('Một dòng\nHai dòng đường\nHook\nBa dòng')
    # Keys that would restyle the text do nothing.
    for k in 'EJRI': a.key(k,ctrl=1); a.key(27)
    a.again(); assert a.text(LYRICS)=='Một dòng\nHai dòng đường\nHook\nBa dòng'; a.close()
def test_vietnamese_keyboard(exe):
    a=App(exe,library('')); a.key(27); a.telex('Đường về nhà xa lắm nhỉ, ngõ vắng đèn khuya'); a.type('\n'); a.telex('Nghĩ gì mà ngẩn ngơ thế'); a.lyrics('Đường về nhà xa lắm nhỉ, ngõ vắng đèn khuya\nNghĩ gì mà ngẩn ngơ thế')
    a.key('F',ctrl=1); a.wait(lambda:a.has(SEARCH),'the search box'); a.telex('nỗi nhớ',SEARCH); a.wait(lambda:a.text(SEARCH)=='nỗi nhớ','the word to look up'); a.wait(lambda:a.spot('TILES'),'its rhymes'); a.key(27)
    a.click('ROWS',0,right=True); a.choose('RENAME'); a.wait(lambda:a.has(TITLE),'the name'); a.telex('Khuya vắng',TITLE); a.until(lambda x:x['name'].startswith('Khuya vắng'),'the name'); a.close()
def test_paste(exe):
    a=App(exe,library('')); a.key(27)
    g.SendMessage(a.w,c.WM_SETTEXT,0,unicodedata.normalize('NFD','Đường về nhà')+'\r\nCâu\thai\u200b\u00a0nhé\rCâu ba')
    a.key('V',ctrl=1); a.lyrics('Đường về nhà\nCâu hai nhé\nCâu ba')
    a.key('A',ctrl=1); a.key('V',ctrl=1); a.lyrics('Đường về nhà\nCâu hai nhé\nCâu ba')
    a.key('C',ctrl=1,shift=1); a.wait(lambda:g.GetWindowText(a.w).replace('\r\n','\n')=='Đường về nhà\nCâu hai nhé\nCâu ba','the copy'); a.close()
def test_sections(exe):
    a=with_beat(exe,times=TIMES)
    a.click('PARTS',1); a.click('SECTION_MENU'); a.choose('SECTIONS'); a.lyrics(SONG+'\n\n[Verse 2]\n')
    a.type('Câu mới'); a.lyrics(SONG+'\n\n[Verse 2]\nCâu mới')
    a.click('SECTION_MENU'); a.choose('AGAIN'); a.lyrics(SONG+'\n\n[Verse 2]\nCâu mới\n\n[Hook]\nPhố xa đèn vàng\nBước chân lang thang')
    assert a.until(lambda x:x['times'][:7]==TIMES,'the times')
    a.click('PARTS',0,right=True); a.choose('PART_DOWN')
    a.until(lambda x:x['lyrics'].startswith('[Hook]\nPhố xa đèn vàng\nBước chân lang thang\n\n[Verse 1]\nĐêm nay') and x['times'][:7]==[6000,6200,8000,-1,500,900,3000],'sections that changed places')
    a.click('PARTS',1,right=True); a.choose('PART_UP'); a.until(lambda x:x['lyrics'].startswith(SONG) and x['times'][:7]==TIMES,'the old order')
    whole=a.song()['lyrics']
    a.click('PARTS',1,right=True); a.choose('DELETE_PART'); a.until(lambda x:x['lyrics'].count('[Hook]')==1,'one hook less')
    a.choose('UNDO_TEXT'); a.until(lambda x:x['lyrics']==whole and x['times'][:7]==TIMES,'the hook with its times')
    a.click('PARTS',2,right=True); a.choose('TWIN_PART'); a.until(lambda x:x['lyrics'].count('Câu mới')==2,'a second copy')
    a.key('Z',ctrl=1); a.lyrics(whole)
    a.click('PARTS',2,right=True); a.choose('SECTION_EDIT'); time.sleep(.2); a.type('Cầu nối'); a.until(lambda x:'[Cầu nối]\nCâu mới' in x['lyrics'],'the new name'); a.close()
def test_section_in_blank_song(exe):
    a=App(exe,library('')); a.click('SECTION_MENU'); a.choose('SECTIONS'); a.type('Câu một\nCâu hai'); a.lyrics('[Verse 1]\nCâu một\nCâu hai')
    a.click('SECTION_MENU'); a.choose('SECTIONS',1); a.type('Điệp'); a.lyrics('[Verse 1]\nCâu một\nCâu hai\n\n[Hook]\nĐiệp')
    a.click('SECTION_MENU'); a.choose('SECTIONS',6); a.type('Đoạn riêng'); a.until(lambda x:x['lyrics'].endswith('[Đoạn riêng]\n'),'a name of its own'); a.close()
def test_lines(exe):
    a=with_beat(exe,times=TIMES); a.caret(1); a.key(c.VK_DOWN,alt=1)
    want=SONG.replace('Đêm nay trời mưa\nAnh chờ em về chưa','Anh chờ em về chưa\nĐêm nay trời mưa')
    a.until(lambda x:x['lyrics']==want and x['times'][:3]==[500,3000,900],'a line that moved with its time')
    a.key(c.VK_UP,alt=1); a.until(lambda x:x['lyrics']==SONG and x['times']==TIMES,'the line back in place')
    a.key('D',ctrl=1); a.until(lambda x:x['lyrics'].count('Đêm nay trời mưa')==2 and x['times'][3]==3000,'the line twice')
    a.key('Z',ctrl=1); a.until(lambda x:x['lyrics']==SONG and x['times']==TIMES,'one line again'); a.close()
def test_rhymes(exe):
    a=App(exe,library('Đêm nay trời mưa\n')); a.caret(1)
    second=lambda:a.song()['lyrics'].split('\n')[1]
    a.click('TILES'); a.until(lambda x:x['lyrics'].count('\n')==1 and len(x['lyrics'])>18,'a rhyme'); first=second(); assert ends(first,'ưa'),first
    a.click('TILES',2); a.until(lambda x:x['lyrics'].split('\n')[1]!=first,'another one in its place'); assert ends(second(),'ưa') and ' ' not in second(),second()
    old=second(); a.key('5',alt=1); a.until(lambda x:x['lyrics'].split('\n')[1]!=old,'the one that Alt+5 brings'); assert ' ' not in second(),second()
    # Two syllables, the same tone
    a.type('\n'); a.key('2',ctrl=1); time.sleep(.3); a.click('TILES'); a.until(lambda x:len(x['lyrics'].split('\n'))==3 and ' ' in x['lyrics'].split('\n')[2],'two syllables')
    a.key('1',ctrl=1); a.click('TONE_1',2); a.type('\nCon đường xưa\n'); time.sleep(.4); a.click('TILES')
    w=a.until(lambda x:x['lyrics'].split('\n')[4:] and x['lyrics'].split('\n')[4],'the same tone'); assert toneless(w) and ends(w,'ưa'),w
    # Any word can be looked up
    a.key('F',ctrl=1); a.wait(lambda:a.has(SEARCH),'the search box'); a.type('tình yêu',SEARCH); time.sleep(.4)
    a.key(13,SEARCH); a.wait(lambda:a.has(LYRICS),'the lyrics to have the keyboard'); a.click('CLEAR_FIND'); a.wait(lambda:not a.spot('CLEAR_FIND'),'the end of the search')
    a.click('PIN'); a.click('PIN'); a.click('TAB_1',4); a.wait(lambda:a.spot('TILES'),'words with a like meaning'); a.close()
def test_words_for_later(exe):
    a=App(exe,library('Đêm nay trời mưa\n',notes='Ý cũ')); a.caret(1); a.click('TILES',1,right=True); a.choose('TILE_NOTE')
    w=a.until(lambda x:x['notes'].startswith('Ý cũ\n') and x['notes'].split('\n')[1],'the word in the notes'); assert ends(w,'ưa'),w
    a.choose('PANEL_TABS',1); a.wait(lambda:a.has(NOTES),'the notes'); a.key('A',NOTES,ctrl=1); a.type('Dòng một\nDòng hai',NOTES)
    a.until(lambda x:x['notes']=='Dòng một\nDòng hai','the notes'); a.click('PANEL_TABS'); a.wait(lambda:a.has(LYRICS),'the lyrics')
    a.click('TILES',1,right=True); a.choose('TILE_FIND'); a.wait(lambda:a.spot('CLEAR_FIND'),'a search for that word')
    a.key(27); a.wait(lambda:not a.spot('CLEAR_FIND'),'the way back with Esc'); a.close()
def test_player(exe):
    a=with_beat(exe,'Câu một \n'); a.caret(0)
    a.click('PLAY'); a.wait(lambda:a.ask(0)>200,'the beat'); a.click('PLAY'); a.wait(a.quiet,'a pause')
    a.key(9); a.wait(a.playing,'Tab to play'); a.key(9); a.wait(a.quiet,'Tab to pause')
    a.key(32); a.wait(lambda:a.text(LYRICS)=='Câu một  \n','a blank in the lyrics'); time.sleep(.2); assert a.quiet()
    a.seek(12000); a.plays(12000,lambda:a.key(9)); a.key(9); a.wait(a.quiet,'a pause')
    # After a click on the player Space plays. The first letter goes into the lyrics again.
    a.click('MUTE'); a.wait(lambda:a.saved()['volume']==0,'silence'); a.click('MUTE'); a.wait(lambda:a.saved()['volume']==80,'sound')
    assert a.has(BEAT); a.key(32,BEAT); a.wait(a.playing,'Space to play'); a.key(32,BEAT); a.wait(a.quiet,'a pause')
    l,t,r,b=a.spot('VOLUME'); a.drag(r-10,(t+b)/2,l+4); a.wait(lambda:a.saved()['volume']<8,'a low volume')
    a.plays(0,lambda:a.key(9,shift=1)); a.close()
def test_loops(exe):
    a=with_beat(exe,times=TIMES); bar=2400
    a.click('LOOP_MENU'); a.choose('LOOP_BARS'); a.until(lambda x:x['practice'] and near(x['loop_to']-x['loop_from'],4*bar,20),'four bars')
    a.key('L',ctrl=1); a.until(lambda x:not x['practice'],'a loop at rest'); a.key('L',ctrl=1); a.until(lambda x:x['practice'],'the loop again')
    a.key(27); a.until(lambda x:x['loop_to']==0,'no loop')
    l,t,r,b=a.spot('WAVE'); y=(t+b)/2; w=r-l; a.drag(l+w*.31,y,l+w*.62)
    x=a.until(lambda x:x['loop_to'] and x,'a loop that was drawn'); n=(x['loop_to']-x['loop_from'])/bar; assert near(n,round(n),.02) and 2<=n<=4,x
    # Its edge can be moved.
    h=a.wait(lambda:a.spot('HANDLE_B'),'the right handle'); a.drag((h[0]+h[2])/2,y,(h[0]+h[2])/2+w*.2); a.until(lambda z:near(z['loop_to']-x['loop_to'],2*bar,30),'a longer loop')
    a.click('NO_LOOP'); a.until(lambda x:x['loop_to']==0,'no loop'); a.click('TEMPO'); a.choose('SNAP')
    a.drag(l+w*.5,y,l+w*.53); x=a.until(lambda x:x['loop_to'] and x,'a short loop'); a.key(9); a.wait(a.playing,'the loop')
    for _ in range(20): time.sleep(.1); assert x['loop_from']-5<=a.ask(0)<=x['loop_to']+5,(a.ask(0),x)
    a.key(9); a.wait(a.quiet,'a pause'); a.key(27); a.click('PARTS',1,right=True); a.choose('LOOP_PART'); a.until(lambda x:x['loop_from']==6000 and x['practice'],'the hook')
    a.click('LOOP_MENU'); a.choose('LOOP_ALL'); a.until(lambda x:x['repeat'] and x['loop_to']==0,'the whole beat'); a.close()
def test_tempo(exe):
    a=with_beat(exe); x=a.song(); assert near(x['bpm'],1000,6) and near((x['bar']-300+1200)%2400,1200,60),(x['bpm'],x['bar'])
    a.click('TEMPO'); a.choose('TWICE'); a.until(lambda x:near(x['bpm'],2000,12) and x['tuned'],'twice the tempo')
    a.click('TEMPO'); a.choose('HALVED'); a.click('TEMPO'); a.choose('FASTER'); a.until(lambda x:x['bpm'] in (1010,1000),'one more')
    for _ in range(8):
        a.click('TEMPO'); a.choose('TAP_TEMPO'); a.wait(a.playing,'the beat to tap to'); r=a.spot('TEMPO'); start=time.perf_counter(); late=0
        for k in range(8):
            time.sleep(max(0,start+k*.5-time.perf_counter())); late=max(late,time.perf_counter()-start-k*.5)
            g.PostMessage(a.w,c.WM_LBUTTONDOWN,1,a.at(r[0]+20,r[1]+12)); g.PostMessage(a.w,c.WM_LBUTTONUP,0,a.at(r[0]+20,r[1]+12))
        if late<.04: break
        a.key(27)           # a busy computer held this script up, not the program: tap once more
    a.until(lambda x:near(x['bpm'],1200,40),'the tapped tempo'); a.key(27); a.key(9); a.wait(a.quiet,'a pause')
    a.click('TEMPO'); a.choose('LISTEN_AGAIN'); a.until(lambda x:near(x['bpm'],1000,6) and not x['tuned'],'the tempo that is heard'); a.close()
def test_times(exe):
    a=with_beat(exe); a.seek(6000); a.caret(1); a.key('T',ctrl=1); t=a.until(lambda x:x['times'][1:2] and x['times'][1]>0 and x['times'][1],'a time'); assert near(t,6000,60),t
    a.seek(1000); a.plays(t,lambda:a.click('LINES',1)); a.key(9); a.wait(a.quiet,'a pause')
    a.seek(9000); a.click('LINES',5); a.until(lambda x:near(x['times'][5],9000,60),'a time from a click on the number')
    a.seek(3000); a.click('PARTS',0,right=True); a.choose('HEADS',3); t=a.until(lambda x:x['times'][0]>0 and x['times'][0],'the time of a section'); assert near(t,3000,60)
    a.plays(t,lambda:a.click('HEADS',2)); a.key(9); a.wait(a.quiet,'a pause')
    r=a.spot('FLAGS'); w=a.spot('WAVE'); a.drag((r[0]+r[2])/2,(r[1]+r[3])/2,(r[0]+r[2])/2+(w[2]-w[0])/4); a.until(lambda x:near(x['times'][0],9000,150),'the flag that was dragged')
    a.caret(1); g.PostMessage(a.field(LYRICS),c.WM_RBUTTONUP,0,a.at(100,40)); a.choose('NO_TIME'); a.until(lambda x:x['times'][1]==-1,'no time')
    a.choose('UNDO_CHANGE'); a.until(lambda x:near(x['times'][1],6000,60),'the time again')
    a.click('BEAT_MENU'); a.choose('NO_TIMES'); a.until(lambda x:not any(t>=0 for t in x['times']),'no times at all')
    a.caret(0); a.type('\nMột dòng nữa'); a.until(lambda x:'nữa' in x['lyrics'],'a new line'); a.choose('UNDO_CHANGE'); a.until(lambda x:near(x['times'][2],6000,60) and near(x['times'][6],9000,60),'the times on their lines'); a.close()
def test_following(exe):
    a=with_beat(exe); a.click('BEAT_MENU'); a.choose('SYNC'); a.wait(a.playing,'the beat')
    for k in range(3): time.sleep(.45); a.key(13,BEAT)
    a.until(lambda x:len([t for t in x['times'] if t>=0])==5,'three lines and two headings')
    a.key(8,BEAT); a.until(lambda x:x['times'][5]==-1,'one step back'); time.sleep(.5); a.key(13,BEAT); time.sleep(.45); a.key(13,BEAT)
    x=a.until(lambda x:len([t for t in x['times'] if t>=0])==6 and x,'every line'); t=x['times']; assert t[0]==t[1]<t[2] and t[4]==t[5]<t[6] and t[3]==-1,t
    # The stage: the arrows go from line to line.
    a.key(9,BEAT); a.wait(a.quiet,'a pause'); a.key(c.VK_HOME,BEAT); a.key(c.VK_DOWN,BEAT); a.key(c.VK_RIGHT,BEAT); a.key(9,BEAT); a.wait(lambda:a.ask(0)>5000,'five seconds later')
    a.key(27,BEAT); a.wait(lambda:a.spot('SECTION_MENU'),'the page')
    a.click('EXPORT'); a.choose('LRC'); a.wait(lambda:(a.tmp/'Bài thử.lrc').exists(),'the lrc file'); s=(a.tmp/'Bài thử.lrc').read_text(encoding='utf-8')
    assert s.count('[00:')==4 and s.splitlines()[0]=='[ti:Bài thử]' and s.splitlines()[1].endswith(']Đêm nay trời mưa'),s
    a.click('EXPORT'); a.choose('SRT'); a.wait(lambda:(a.tmp/'Bài thử.srt').exists(),'the srt file'); s=(a.tmp/'Bài thử.srt').read_text(encoding='utf-8')
    assert s.startswith('1\n00:00:0') and s.count(' --> ')==4 and 'Phố xa đèn vàng' in s,s
    a.click('EXPORT'); a.choose('TXT'); a.wait(lambda:(a.tmp/'Bài thử.txt').exists(),'the text file'); assert (a.tmp/'Bài thử.txt').read_text(encoding='utf-8')==SONG+'\n'; a.close()
def test_takes(exe):
    # The beat starts a bar earlier. Whoever stops before the voice is due leaves nothing behind.
    a=with_beat(exe); a.seek(5000); a.plays(2600,lambda:a.key('R',ctrl=1)); a.key('R',ctrl=1); a.wait(a.quiet,'a pause'); assert not list(a.base.glob('take-*'))
    a.key('R',ctrl=1); a.wait(lambda:a.ask(0)>5900,'a second of the voice'); a.key('R',ctrl=1)
    t=a.until(lambda x:x['takes'] and x['takes'][0],'a take'); f=a.base/t['file']; assert near(t['at'],2600,60) and near(t['lead'],2400,30) and 3100<t['length']<6400 and near(f.stat().st_size,44+t['length']*88.2,400),(t,f.stat().st_size)
    a.click('RECORD'); a.wait(lambda:a.ask(0)>5400,'another voice'); a.click('RECORD'); a.until(lambda x:len(x['takes'])==2,'another one')
    a.plays(t['at'],lambda:a.click('TAKES')); a.wait(lambda:a.quiet() or a.click('TAKES'),'silence')
    a.click('TAKE_MENU'); a.choose('TAKE_LATER'); a.until(lambda x:x['takes'][0]['at']==t['at']+20,'a later start'); a.wait(a.playing,'how that sounds'); a.wait(a.quiet,'the end of the take')
    # Undo brings the deleted take back and keeps what was recorded in between.
    a.seek(0)
    for _ in range(6):
        old=a.song()['takes']; a.click('TAKE_MENU'); a.choose('TAKE_DELETE'); a.until(lambda x:len(x['takes'])==len(old)-1,'one take less')
        a.click('RECORD'); a.wait(lambda:a.ask(0)>300,'a short voice'); a.click('RECORD'); new=a.until(lambda x:len(x['takes'])==len(old) and x['takes'],'the new take')
        if a.offers('UNDO_CHANGE'): break          # the note stays for some seconds only
    a.choose('UNDO_CHANGE'); a.until(lambda x:[t['file'] for t in x['takes']]==[t['file'] for t in old+new[-1:]],'the old take beside the new one'); names=[t['name'] for t in a.song()['takes']]; assert len(set(names))==len(names),names
    f=a.base/old[0]['file']; keep=len(a.song()['takes'])-1
    a.click('TAKE_MENU'); a.choose('TAKE_DELETE'); a.until(lambda x:len(x['takes'])==keep,'one take less'); assert f.exists(); a.again(); assert not f.exists() and len(list(a.base.glob('take-*')))==keep,(f,list(a.base.iterdir()),a.song()['takes'])
    # A click on the wave must not move the beat now. Going to another song keeps what was said.
    n=len(a.song()['takes']); a.seek(2000); a.click('RECORD'); a.wait(lambda:a.ask(0)>2600,'the voice'); a.seek(15000); time.sleep(.2); assert a.playing() and a.ask(0)<9000,a.ask(0)
    a.click('NEW_SONG'); a.wait(lambda:len(a.saved()['songs'])==2 and len(a.saved()['songs'][1]['takes'])==n+1,'the take in its song')
    # Without a beat too, and closing while it records keeps the take.
    a.key('R',ctrl=1); time.sleep(.7); a.close(); assert len(a.song()['takes'])==1
def test_songs(exe):
    a=App(exe,library('Lời một',more=[{'name':'Hai','lyrics':'Lời hai'},{'name':'Ba','lyrics':'Lời ba'},{'name':'Bốn','lyrics':'Lời bốn'}]))
    names=lambda:[s['name'] for s in a.saved()['songs']]
    a.click('ROWS',1); a.wait(lambda:a.text(LYRICS)=='Lời hai','the second song'); a.type('Mới '); a.click('ROWS',0); a.wait(lambda:a.text(LYRICS)=='Lời một','the first song')
    a.wait(lambda:a.saved()['songs'][1]['lyrics'] in ('Mới Lời hai','Lời haiMới '),'what was typed there')
    a.key('N',ctrl=1); a.wait(lambda:len(names())==5 and a.text(LYRICS)=='','a new song'); a.key('N',ctrl=1); time.sleep(.6); assert len(names())==5,'one empty song is enough'
    a.type('Câu đầu'); a.until(lambda x:x['lyrics']=='Câu đầu','its first line'); a.click('ROWS',0,right=True); a.choose('RENAME'); a.wait(lambda:a.has(TITLE),'the name'); a.type('Tên',TITLE); a.key(13,TITLE)
    a.wait(lambda:names()[0]=='Tên' and a.has(LYRICS),'the new name')
    a.click('ROWS',0,right=True); a.choose('TWIN'); a.wait(lambda:names()[0]=='Tên (bản 2)' and len(names())==6,'a copy')
    a.click('ROWS',0,right=True); a.choose('DELETE_SONG'); a.wait(lambda:names()[0]=='Tên','one song less'); a.choose('RESTORE_SONG'); a.wait(lambda:names()[0]=='Tên (bản 2)','the song again')
    # The list narrows down while a name or a word from the lyrics is typed.
    r=a.spot('NEW_SONG'); a.press((r[0]+r[2])/2,r[3]+27); a.wait(lambda:a.has(FILTER),'the filter'); a.type('lời bốn',FILTER); a.wait(lambda:a.spot('ROWS',5) and not a.spot('ROWS',1),'only one song')
    a.key(13,FILTER); a.wait(lambda:a.text(LYRICS)=='Lời bốn','the song that was found'); a.key(27,FILTER); a.close()
def test_old_versions(exe):
    a=App(exe,library('Bản một')); a.key('S',ctrl=1); a.key('A',ctrl=1); a.type('Bản hai'); a.key('S',ctrl=1); a.until(lambda x:len(x['past'])==2,'two versions')
    a.click('VIEW_MENU'); a.choose('HISTORY'); a.choose('OLD_TEXTS'); a.lyrics('Bản một'); a.choose('UNDO_TEXT'); a.lyrics('Bản hai')
    a.again(); assert (a.base/'backup-1.json').exists() or list(a.base.glob('backup-?.json')); a.close()
def test_beat_files(exe):
    d=Path(tempfile.mkdtemp(prefix='in-',dir=data)); (d/'Nhạc nền.wav').write_bytes(TRACK); (d/'Hỏng.mp3').write_bytes(b'khong phai nhac'*400)
    a=App(exe,library('Câu một'),env={'VAN_TEST_OPEN':str(d/'Nhạc nền.wav')}); a.click('OPEN_BEAT')
    x=a.until(lambda x:x['track']=='Nhạc nền.wav' and x['bpm'] and x,'the beat'); assert (a.base/x['file']).read_bytes()==TRACK and near(x['length'],24000,30),x
    a.click('BEAT_MENU'); a.choose('NO_BEAT'); a.until(lambda x:x['track']=='' and x['bpm']==0,'no beat'); a.wait(lambda:a.spot('OPEN_BEAT'),'a place for another')
    a.choose('UNDO_CHANGE'); a.until(lambda y:y['file']==x['file'] and y['bpm']==x['bpm'],'the beat again'); a.wait(lambda:a.spot('PLAY'),'the player'); a.close()
    a=App(exe,library('Câu một'),env={'VAN_TEST_OPEN':str(d/'Hỏng.mp3')}); a.click('OPEN_BEAT'); a.answer(); assert not a.song().get('track'); a.close(); assert not list(a.base.glob('beat-*')); shutil.rmtree(d)
def drop_file(a,path):
    """What Explorer sends when a file is dropped on the window."""
    k=ctypes.windll.kernel32; k.GlobalAlloc.restype=k.GlobalLock.restype=ctypes.c_void_p; k.GlobalLock.argtypes=k.GlobalUnlock.argtypes=[ctypes.c_void_p]
    raw=(20).to_bytes(4,'little')+bytes(12)+(1).to_bytes(4,'little')+(str(path)+'\0\0').encode('utf-16-le'); h=k.GlobalAlloc(0x42,len(raw)); p=k.GlobalLock(h); ctypes.memmove(p,raw,len(raw)); k.GlobalUnlock(h)
    u.PostMessageW.argtypes=[ctypes.c_void_p,ctypes.c_uint,ctypes.c_void_p,ctypes.c_void_p]; assert u.PostMessageW(a.w,c.WM_DROPFILES,h,None)
def test_dropped_files(exe):
    a=App(exe,library('Câu một')); f=a.tmp/'Lời cũ.lrc'; f.write_text('[ti:Tên]\n[00:01.50]Một hai\n[00:03.00]Ba bốn\n',encoding='utf-8'); drop_file(a,f)
    x=a.until(lambda x:x['name']=='Lời cũ' and x,'the song from the file'); assert x['lyrics']=='Một hai\nBa bốn' and x['times']==[1500,3000],x
    b=a.tmp/'Beat kéo thả.wav'; b.write_bytes(TRACK); drop_file(a,b); a.until(lambda x:x['track']=='Beat kéo thả.wav' and x['times']==[1500,3000],'the beat that was dropped')
    p=a.tmp/'ảnh.png'; p.write_bytes(b'x'); drop_file(a,p); a.answer(); assert a.song()['track']=='Beat kéo thả.wav'; a.close()
def test_views(exe):
    a=with_beat(exe,times=TIMES); a.key(0x74); a.wait(lambda:a.spot('LINES',1) and not a.spot('SECTION_MENU'),'the stage')
    a.key(0x70,BEAT); a.wait(lambda:a.spot('BACK'),'the keys'); a.key(27,BEAT); a.wait(lambda:not a.spot('BACK') and a.spot('SYNC'),'the stage'); a.key(27,BEAT); a.wait(lambda:a.spot('SECTION_MENU'),'the page')
    a.key('B',ctrl=1); a.wait(lambda:not a.spot('NEW_SONG') and a.saved()['collapsed'],'room for the page'); a.key('B',ctrl=1); a.wait(lambda:a.spot('NEW_SONG'),'the list')
    for _ in range(3): a.key(c.VK_ADD,ctrl=1)
    a.wait(lambda:a.saved()['size']==22,'larger letters'); a.key('0',ctrl=1); a.wait(lambda:a.saved()['size']==19,'the usual size')
    a.click('VIEW_MENU'); a.choose('COLOURS'); a.wait(lambda:a.saved()['plain'],'no colours'); a.click('VIEW_MENU'); a.choose('COLOURS'); a.wait(lambda:not a.saved()['plain'],'colours')
    for k,z in ((4,150),(0,90),(1,100)): a.click('VIEW_MENU'); a.choose('ZOOM',k); a.wait(lambda:a.saved()['zoom']==z,f'{z} percent'); assert a.spot('SECTION_MENU')
    a.close()
def test_sizes(exe):
    a=with_beat(exe,times=TIMES)
    for w,h in ((900,600),(1060,640),(1920,1040),(2560,1400),(1200,700)):
        g.SetWindowPos(a.w,0,0,0,w,h,c.SWP_NOMOVE|c.SWP_NOZORDER|c.SWP_NOACTIVATE); time.sleep(.5); r=g.GetClientRect(a.w)
        for id in ('SECTION_MENU','PLAY','TEMPO','RECORD','BEAT_MENU','EXPORT','STAGE','WAVE','TILES','LINES'):
            q=a.wait(lambda:a.spot(id,1 if id=='LINES' else 0),f'{id} at {w}x{h}'); assert q[0]>=0 and q[1]>=0 and q[2]<=r[2]+1 and q[3]<=r[3]+1,(id,q,r)
        # Buttons in one row stay apart.
        row=sorted(a.spot(x) for x in ('PLAY','REPLAY','LOOP_MENU','TEMPO','MUTE','RECORD','BEAT_MENU')); assert all(x[2]<=y[0]+1 for x,y in zip(row,row[1:])),(w,row)
        row=sorted(filter(None,(a.spot(x) for x in ('SIDEBAR','STAGE','EXPORT','VIEW_MENU','MINIMIZE','MAXIMIZE','SHUT')))); assert all(x[2]<=y[0]+1 for x,y in zip(row,row[1:])),(w,row)
    a.close()
def test_long_song(exe):
    long='\n'.join(f'[Verse {k//9+1}]' if k%9==0 else f'Hai giờ sáng thành phố vẫn thức cùng màn đêm {k}' for k in range(180)); n=179
    a=with_beat(exe,long,line=n+1)
    def shown(i): r=a.spot('LINES',i); w=a.spot('SECTION_MENU'); d=a.spot('PLAY'); return r and r[1]>w[3] and r[3]<d[1]
    a.wait(lambda:shown(n),'the line where writing stopped'); a.type('\nCâu nữa\nVà nữa'); a.until(lambda x:x['lyrics'].endswith('Và nữa'),'two more lines'); a.wait(lambda:shown(n+2),'the new line')
    a.click('PARTS',0); a.wait(lambda:shown(1),'the first section'); a.caret(60); a.type('!'); a.wait(lambda:shown(60),'the line in the middle')
    g.SetWindowPos(a.w,0,0,0,1100,620,c.SWP_NOMOVE|c.SWP_NOZORDER|c.SWP_NOACTIVATE); time.sleep(.6); a.wait(lambda:shown(60),'the same line in a small window')
    # Letters appear at once, also in a long text.
    k=g.SendMessage(a.field(LYRICS),c.WM_GETTEXTLENGTH,0,0); t=time.perf_counter()
    for ch in 'viết thật nhanh trong một bài dài': g.PostMessage(a.field(LYRICS),c.WM_CHAR,ord(ch),1)
    a.wait(lambda:g.SendMessage(a.field(LYRICS),c.WM_GETTEXTLENGTH,0,0)==k+33,'the letters'); t=(time.perf_counter()-t)*1000/33; assert t<60,f'{t:.0f} ms a letter'; a.close()
def test_data_of_older_versions(exe):
    old={'songs':[{'name':'Cũ','lyrics':'A\nB\nC','file':'','cues':[{'name':'Verse','ms':500,'line':1},{'name':'Hook','ms':9000,'line':3}]}],'current':0,'seq':2}
    a=App(exe,old); x=a.until(lambda x:not x.get('cues') and x,'the songs as this version writes them'); assert x['lyrics']=='[Verse]\nA\nB\n[Hook]\nC' and x['times']==[500,-1,-1,9000,-1],x
    assert json.loads((a.base/'sessions-v6.json').read_text(encoding='utf-8'))==old; a.close()
def explains(exe,text):
    """With such a file the program only says what is wrong, ends, and leaves the file as it is."""
    d=Path(tempfile.mkdtemp(prefix='bad-',dir=data)); (d/'VanBlood').mkdir(); f=d/'VanBlood/sessions.json'; f.write_text(text,encoding='utf-8')
    si=subprocess.STARTUPINFO(); si.dwFlags=subprocess.STARTF_USESHOWWINDOW; si.wShowWindow=0
    p=subprocess.Popen([str(exe)],startupinfo=si,creationflags=0x08000000,env={**os.environ,'LOCALAPPDATA':str(d),'VAN_TEST_PROFILE':'1','VAN_TEST_MANY':'1'})
    try:
        end=time.time()+12; box=None
        while not box and time.time()<end:
            time.sleep(.05); out=[]; g.EnumWindows(lambda h,_:out.append(h) or True,None)
            for h in out:
                try:
                    if g.GetClassName(h)=='VanPopup' and win32process.GetWindowThreadProcessId(h)[1]==p.pid: box=h
                except Exception: pass
        assert box,'no explanation'; g.PostMessage(box,c.WM_KEYDOWN,c.VK_RETURN,1); p.wait(12); assert p.returncode==0 and f.read_text(encoding='utf-8')==text and len(list(f.parent.iterdir()))==1,list(f.parent.iterdir())
    finally:
        if p.poll() is None: p.kill()
    shutil.rmtree(d)
def test_unreadable_data(exe): explains(exe,'{"songs":[{"na')
def test_data_of_a_newer_version(exe): explains(exe,json.dumps({**library(),'version':8,'something new':[1]}))
def test_damaged_data(exe):
    # The newest copy that can be read takes over, and the damaged file is kept.
    old=json.dumps(library('Lời của hôm trước')).encode(); bad=json.dumps(library('Lời mới')).encode()[:-40]
    a=App(exe,bad.decode(),files=[('previous.json',b'\0'*300)]+[(f'backup-{k}.json',old) for k in range(1,8)],note=True)
    kept=a.base/'sessions-hong.json'; a.wait(lambda:kept.exists() and kept.read_bytes()==bad,'the damaged file'); assert a.text(LYRICS)=='Lời của hôm trước'; a.type('!'); a.until(lambda x:'!' in x['lyrics'],'the songs again'); a.close()
def test_held_file(exe):
    """Another program, such as a virus scanner, keeps the file with the songs to itself."""
    import win32file
    a=App(exe,library('Một')); files=lambda:sorted(x.name for x in a.base.iterdir()); before=files(); a.caret(0)
    def hold(): return a.wait(lambda:grab(),'the file')
    def grab():
        try: return win32file.CreateFile(str(a.store),win32file.GENERIC_READ,0,None,win32file.OPEN_EXISTING,0,None)
        except win32file.error: return None
    # For a moment: nobody needs to know.
    h=hold(); a.type(' hai'); time.sleep(1); assert not a.offers('TXT') and g.IsWindowEnabled(a.w); h.Close(); a.lyrics('Một hai')
    # For long: a message that does not get in the way of writing.
    h=hold(); a.type(' ba'); a.wait(lambda:a.offers('TXT'),'a message'); a.snap('held-file'); a.type(' bốn'); assert g.IsWindowEnabled(a.w) and a.text(LYRICS)=='Một hai ba bốn'; h.Close(); a.lyrics('Một hai ba bốn')
    # Until the end: closing waits a little.
    a.type(' năm'); h=hold(); g.PostMessage(a.w,c.WM_CLOSE,0,0); time.sleep(.4); h.Close(); a.p.wait(10); a.p.communicate(); assert a.song()['lyrics']=='Một hai ba bốn năm'
    assert set(files())-set(before)<={'previous.json'} | {f'backup-{k}.json' for k in range(1,8)},(before,files())
def test_slow_disk(exe):
    """A virus scanner holds every file for two seconds. The window goes on, and nothing gets lost when it closes."""
    d=Path(tempfile.mkdtemp(prefix='run-',dir=data)); (d/'Beat lạ.wav').write_bytes(TRACK); out=ctypes.c_size_t()
    a=App(exe,library('Một'),env={'VAN_TEST_SLOW':'2000','VAN_TEST_PROFILE':'4','VAN_TEST_MANY':None,'VAN_TEST_OPEN':str(d/'Beat lạ.wav')}); a.caret(0); a.type(' hai'); a.click('OPEN_BEAT'); start=time.time(); worst=0
    while not a.spot('PLAY'):
        t=time.time(); u.SendMessageTimeoutW(a.w,c.WM_NULL,0,0,0,9000,ctypes.byref(out)); worst=max(worst,time.time()-t); a.type(' x'); assert time.time()-start<20,'no beat'
    assert time.time()-start>1.5 and worst<1.2,f'the beat came after {time.time()-start:.1f}s, the window stood still for {worst:.1f}s'
    # It is out of sight at once, however long the disk takes, and a new one waits for it.
    a.type('!'); words=a.text(LYRICS); g.PostMessage(a.w,c.WM_CLOSE,0,0); t=time.time()
    while g.IsWindow(a.w) and g.IsWindowVisible(a.w): time.sleep(.02)
    assert time.time()-t<1.2,f'in view for {time.time()-t:.1f}s after it was closed'
    old=a.p; a.launch(); assert old.wait(1)==0 and time.time()-t>1.5 and a.text(LYRICS)==words and words.endswith('!'),(a.text(LYRICS),words); a.wait(lambda:a.spot('PLAY'),'the beat again'); a.close(); shutil.rmtree(d)
def kept_codes():
    """Real codes that are kept back for these tests: two for good, a blocked one and two for a trial."""
    rows=[r for r in codes.read() if r['Đưa cho'].startswith('Thử máy')]; open_=[r['Mã'] for r in rows if not codes.days_of(r) and not r['Khóa']]
    return codes,open_,[r['Mã'] for r in rows if r['Khóa']],[(int(r['Số'])-1,r['Mã']) for r in rows if codes.days_of(r)]
ASK={'VAN_TEST_GATE':'1'}
def asking(exe,songs=None,license=None,**also): return App(exe,songs,files=[('license.json',json.dumps(license).encode())] if license else [],env=ASK,**also)
def copied(a,text): g.SendMessage(a.w,c.WM_SETTEXT,0,text)         # the title stands for the clipboard
def opens(a,code=None):
    """The songs are open. Returns license.json, as soon as it has this code."""
    def read():
        try: x=json.loads((a.base/'license.json').read_text(encoding='utf-8')); return x if not code or x['code']==code.replace('-','') else None
        except (ValueError,OSError): return None
    a.wait(lambda:a.spot('SIDEBAR') and not a.asks(),'the songs'); return a.wait(read,'the license on the disk')
@secret
def test_code_by_hand(exe):
    _,(code,_),_,_=kept_codes(); a=asking(exe,size=None); assert a.asks() and not a.store.exists() and not a.spot('SAVE_WORDS')
    def put(text):
        for ch in text: g.PostMessage(a.w,c.WM_CHAR,ord(ch),1); time.sleep(.004)
    # Dashes, small letters, a letter that no code has, and a wrong symbol that gets corrected.
    put('o-'+code[:6].lower()+('2' if code[6]!='2' else '3')); a.wait(lambda:a.spot('CLEAR_CODE'),'the first symbols'); a.key(c.VK_BACK,BEAT); put(code[6:]); assert opens(a)['code']==code.replace('-','')
    a.wait(lambda:a.offers('SETTLE_IN'),'the offer of an icon'); a.again(); assert not a.asks() and a.spot('SIDEBAR'); a.wait(lambda:a.offers('HELP'),'the hint about Tab'); a.close()
@secret
def test_code_by_mouse_and_clipboard(exe):
    codes,(code,_),_,_=kept_codes(); a=asking(exe); copied(a,'Chào bạn'); a.click('PASTE'); time.sleep(.3); assert a.asks()
    copied(a,codes.MESSAGE.replace('{mã}',code)); a.click('PASTE'); opens(a); a.close()
    # The message has a link as well, as soon as there is something to download.
    e=asking(exe); copied(e,codes.WITH_LINK.replace('{mã}',code).replace('{link}',updates.link())); g.PostMessage(e.w,c.WM_SETFOCUS,0,0); opens(e); e.close()
    # Coming back from the chat with the message copied is enough.
    b=asking(exe); copied(b,f'Mã đây nè: {code.lower()} nha'); g.PostMessage(b.w,c.WM_SETFOCUS,0,0); opens(b); b.close()
    d=asking(exe); copied(d,code.replace('-',' ')); d.key('V',BEAT,ctrl=1); opens(d); d.close()
@secret
def test_codes_that_do_not_open(exe):
    codes,(code,_),(blocked,),_=kept_codes(); a=asking(exe); number=codes.number_of(codes.plain(code)); made=codes.make_code(number); later=codes.make_code(150000)
    typo=code[:-1]+codes.SYMBOLS[(codes.SYMBOLS.index(code[-1])+1)%20]
    for x in (typo,made,later,blocked,code[:-1]):
        copied(a,x); g.PostMessage(a.w,c.WM_SETFOCUS,0,0); a.click('PASTE'); time.sleep(.5); assert a.asks() and not (a.base/'license.json').exists(),x
    a.key(27,BEAT); time.sleep(.2); assert a.asks(); a.close(); assert not a.store.exists()
@secret
def test_trial(exe):
    codes,(code,_),_,((number,trial),_)=kept_codes(); now=(datetime.date.today()-datetime.date(1970,1,1)).days; mine=lambda since,seen:{'code':codes.plain(trial),'since':since,'seen':seen,'trials':[{'number':number,'since':since}],'ran':'0.8.0'}
    a=asking(exe,library()); copied(a,trial); a.click('PASTE'); x=opens(a); one=[{'number':number,'since':now}]; assert x['since']==now and x['trials']==one,x; a.wait(lambda:a.saved().get('trials')==one,'the trial next to the songs'); a.close()
    # It goes on where it was when only license.json is gone.
    j=json.loads(a.store.read_text(encoding='utf-8')); j['trials'][0]['since']=now-28; e=asking(exe,j,size=None); copied(e,trial); e.click('PASTE'); assert opens(e)['since']==now-28; e.wait(lambda:e.offers('NEW_CODE'),'a word about the last days'); e.close()
    b=asking(exe,library(),mine(now-27,now-1),size=None); assert not b.asks(); b.wait(lambda:b.offers('NEW_CODE'),'a word about the last days'); b.close()
    # The days are over, also when the clock goes back. The words can still be taken along, and the same code does not start again.
    for license in (mine(now-30,now-1),mine(now-20,now+15)):
        d=asking(exe,library(),license); assert d.asks(); copied(d,trial); d.click('PASTE'); time.sleep(.5); assert d.asks()
    d.click('SAVE_WORDS'); f=d.tmp/'Lời viết trong VẦN.txt'; d.wait(f.exists,'the words'); time.sleep(.2); assert 'Đêm nay trời mưa' in f.read_text(encoding='utf-8')
    copied(d,code); d.click('PASTE'); opens(d,code); assert d.text(LYRICS)==SONG; d.close()
@secret
def test_another_code(exe):
    codes,(code,other),_,_=kept_codes(); a=asking(exe,library(),{'code':codes.plain(code),'since':20000,'seen':20000,'ran':'0.7.9'},size=None); a.wait(lambda:a.offers('NEWS_CARD'),'a word about the new version')
    a.caret(1); a.type('!'); a.click('VIEW_MENU'); a.choose('ABOUT'); a.choose('NEW_CODE'); a.wait(a.asks,'the question'); assert 'trời mưa!' in a.song()['lyrics']
    a.key(27,BEAT); a.wait(lambda:a.spot('SIDEBAR'),'the way back'); assert 'trời mưa!' in a.text(LYRICS); a.click('VIEW_MENU'); a.choose('ABOUT'); a.choose('NEW_CODE'); a.wait(a.asks,'the question')
    copied(a,other); a.click('PASTE'); opens(a,other); a.type('?'); a.until(lambda x:'?' in x['lyrics'],'writing goes on'); a.close()
def test_cards(exe):
    a=App(exe,library())
    for card in ('NEWS_CARD','SOURCES_CARD'):
        a.click('VIEW_MENU'); a.choose('ABOUT'); a.choose(card); a.wait(lambda:a.spot('BACK') and not a.spot('SECTION_MENU'),'the card'); a.snap(card.lower()); a.key(27,BEAT); a.wait(lambda:a.spot('SECTION_MENU'),'the page')
    a.close()
def test_two_versions(exe):
    """A newer copy takes over from an open older one. An older or equal copy leaves it alone."""
    env=lambda version:{'VAN_TEST_PROFILE':'2','VAN_TEST_MANY':None,'VAN_TEST_VERSION':str(version)}
    a=App(exe,library(),env=env(700)); a.caret(1); a.type(' rơi'); b=App(exe,home=a.tmp,env=env(800)); assert a.p.wait(10)==0 and 'trời mưa rơi' in b.text(LYRICS)
    for v in (700,800):
        si=subprocess.STARTUPINFO(); si.dwFlags=subprocess.STARTF_USESHOWWINDOW; si.wShowWindow=0
        p=subprocess.run([str(exe)],startupinfo=si,creationflags=0x08000000,timeout=10,env={k:x for k,x in {**os.environ,'LOCALAPPDATA':str(b.tmp),**env(v)}.items() if x}); assert p.returncode==0; b.alive()
    # Closed and opened again at once: the new one waits until the old one is gone.
    b.type('?'); g.PostMessage(b.w,c.WM_CLOSE,0,0); old=b.p; b.launch(); assert old.wait(5)==0 and '?' in b.text(LYRICS)
    b.type('!'); b.until(lambda x:'!' in x['lyrics'],'writing goes on'); b.close()
def entry(a,**change):
    """What Windows knows about the installed app. Tests have a key of their own."""
    path='Software\\VanBloodQA\\'+a.tmp.name
    try: k=winreg.OpenKey(winreg.HKEY_CURRENT_USER,path,0,winreg.KEY_ALL_ACCESS)
    except FileNotFoundError: return None
    with k:
        for x,v in change.items(): winreg.SetValueEx(k,x,0,winreg.REG_DWORD,v)
        return {winreg.EnumValue(k,i)[0]:winreg.EnumValue(k,i)[1] for i in range(winreg.QueryInfoKey(k)[1])}
def popup_of(p):
    """The question or notice of a program without a window."""
    end=time.time()+15
    while time.time()<end:
        time.sleep(.05); out=[]; g.EnumWindows(lambda h,_:out.append(h) or True,None)
        for h in out:
            try:
                if g.GetClassName(h)=='VanPopup' and win32process.GetWindowThreadProcessId(h)[1]==p.pid: return h
            except Exception: pass
    raise AssertionError('no question')
def test_own_place(exe):
    """Into the programs of the computer with one click, up to date after a newer copy ran, and out again."""
    env={'VAN_TEST_PROFILE':'3','VAN_TEST_MANY':None}; new=Path(exe).read_bytes(); a=App(exe,library(),env=env); icons=[a.tmp/'Desktop/VẦN.lnk',a.tmp/'Start/VẦN.lnk']; prog=a.tmp/'Programs/VAN/Van.exe'
    assert entry(a) is None; a.click('VIEW_MENU'); a.choose('SETTLE_IN'); a.wait(lambda:all(x.exists() for x in icons),'the icons'); e=entry(a); number=e['Number']
    assert prog.read_bytes()==new and e['DisplayName']=='VẦN' and e['UninstallString']==f'"{prog}" /remove' and e['DisplayVersion']==f'{number//10000}.{number//100%100}.{number%100}',e
    a.click('VIEW_MENU'); a.wait(lambda:a.offers('ABOUT'),'the menu'); assert not a.offers('SETTLE_IN'); a.close()
    # The same version leaves the copy alone, a newer one replaces it.
    prog.write_bytes(b'old'); a.launch(); assert prog.read_bytes()==b'old'; a.close(); entry(a,Number=700); a.launch(); a.wait(lambda:entry(a)['Number']==number,'the newer copy'); assert prog.read_bytes()==new and not list(prog.parent.glob('Van.exe.*')); a.close()
    # Windows starts the copy itself with /remove. An open VẦN saves and closes first.
    b=App(prog,home=a.tmp,env=env); b.caret(1); b.type(' rơi'); si=subprocess.STARTUPINFO(); si.dwFlags=subprocess.STARTF_USESHOWWINDOW; si.wShowWindow=0
    def remove(key):
        p=subprocess.Popen([str(prog),'/remove'],startupinfo=si,creationflags=0x08000000,env={**{k:v for k,v in os.environ.items() if k!='VAN_TEST_MANY'},'LOCALAPPDATA':str(a.tmp),'VAN_TEST_PROFILE':'3','VAN_TEST_SAVE':str(a.tmp)})
        try: g.PostMessage(popup_of(p),c.WM_KEYDOWN,key,1); return p
        except: p.kill(); raise
    p=remove(c.VK_ESCAPE); assert p.wait(10)==0 and prog.exists() and entry(a) and b.p.wait(5)==0
    assert 'trời mưa rơi' in json.loads(b.store.read_text(encoding='utf-8'))['songs'][0]['lyrics']
    p=remove(c.VK_RETURN); time.sleep(.5); g.PostMessage(popup_of(p),c.WM_KEYDOWN,c.VK_RETURN,1); assert p.wait(10)==0
    assert not prog.parent.exists() and not any(x.exists() for x in icons) and entry(a) is None and b.store.exists(),list(a.tmp.rglob('*'))
    shutil.rmtree(a.tmp,ignore_errors=True)
# Newer versions come out of a shop on this computer. The program under test says that it is 0.1.0, and the same program
# with some bytes behind it is the newer one.
NOT_LOOKED,ASKING,LOADING,READY,BY_HAND,REFUSED,UNREACHED,NEWEST=range(8)       # see update.c
VERSION=updates.constant('VERSION')
def older(exe,shop,songs=None,**env):
    data.mkdir(exist_ok=True); home=Path(tempfile.mkdtemp(prefix='run-',dir=data)); mine=home/'Van.exe'; mine.write_bytes(Path(exe).read_bytes())
    return App(mine,songs or library(),env={'VAN_TEST_VERSION':'100','VAN_TEST_UPDATE':shop.url+'/latest.txt',**env},home=home)
def looks(a): return a.wait(lambda:a.ask(23) not in (NOT_LOOKED,ASKING,LOADING) and a.ask(23),'an answer')
def look_by_hand(a,shop):
    n=shop.asked.count('/latest.txt'); a.click('VIEW_MENU'); a.choose('ABOUT'); a.choose('LOOK_NEWER'); a.wait(lambda:shop.asked.count('/latest.txt')>n,'a question to the shop'); time.sleep(.05); return looks(a)
def beside(a): return sorted(x.name for x in a.tmp.glob('Van.exe*'))
@secret
def test_newer_version(exe):
    """It comes while somebody writes. One click goes on with it, and so does any other end."""
    new=Path(exe).read_bytes()+b'newer'; shop=updates.Shop(); shop.offer(VERSION,new)
    env={'VAN_TEST_PROFILE':'5','VAN_TEST_MANY':None}; a=older(exe,shop,**env); a.wait(lambda:a.spot('RENEW'),'the button'); assert Path(a.exe).read_bytes()==new and beside(a)==['Van.exe','Van.exe.old'] and a.ask(23)==READY
    a.caret(1); a.type(' rơi'); a.click('RENEW'); a.follow(); assert 'trời mưa rơi' in a.text(LYRICS) and 'trời mưa rơi' in a.song()['lyrics']
    # The new one looks as well, finds nothing newer, and clears the old one away.
    assert looks(a)==NEWEST and not a.spot('RENEW'); a.wait(lambda:beside(a)==['Van.exe'],'the end of the old file'); a.type('!'); a.until(lambda x:'!' in x['lyrics'],'writing goes on'); a.close()
    # Without a click it is what starts the next time, even when nobody closed the old one.
    b=older(exe,shop); b.wait(lambda:b.spot('RENEW'),'the button'); b.p.kill(); b.p.wait(); del b.env['VAN_TEST_VERSION']; b.launch(); assert looks(b)==NEWEST; b.close(); shop.close()
@secret
def test_newer_version_with_little_room(exe):
    """No room for the button: a dot, and a row in the menu. On the code screen it stands in the corner."""
    shop=updates.Shop(); shop.offer(VERSION,Path(exe).read_bytes()+b'newer'); home=Path(tempfile.mkdtemp(prefix='run-',dir=data)); mine=home/'Van.exe'; mine.write_bytes(Path(exe).read_bytes())
    env={'VAN_TEST_VERSION':'100','VAN_TEST_UPDATE':shop.url+'/latest.txt'}; a=App(mine,library(),env=env,size=(900,600),home=home); assert looks(a)==READY and not a.spot('RENEW'); a.snap('newer-small'); a.click('VIEW_MENU'); a.choose('RENEW'); a.follow(); assert looks(a)==NEWEST; a.close()
    b=older(exe,shop,VAN_TEST_GATE='1'); assert b.asks(); b.wait(lambda:b.spot('RENEW'),'the button'); b.snap('newer-gate'); b.click('RENEW'); b.follow(); assert b.asks() and looks(b)==NEWEST and not b.spot('RENEW'); b.close(); shop.close()
@secret
def test_newer_versions_that_are_not(exe):
    """What is not signed, not whole, not newer or not able to run never gets near the program."""
    was=Path(exe).read_bytes(); shop=updates.Shop(); a=older(exe,shop); note=lambda v,x,key=None:updates.note(v,x,shop.url+'/Van.exe',key)
    assert looks(a)==UNREACHED                      # an empty shop
    good=note(VERSION,was+b'newer'); stranger=note(VERSION,was+b'newer',updates.Pair())
    cases=[('the same',note('0.1.0',was),was,NEWEST),('older',note('0.0.9',was),was,NEWEST),('signed by somebody else',stranger,was+b'newer',UNREACHED),
        ('another number under our signature',good.replace(VERSION.encode(),b'9.9.9'),was+b'newer',UNREACHED),('a line more',good.replace(b'VAN\n',b'VAN\nsize 5\n'),was+b'newer',UNREACHED),
        ('no signature',good[:good.index(b'sign ')],was+b'newer',UNREACHED),('half a signature',good[:-40],was+b'newer',UNREACHED),('a web page',b'<html>'+b'x'*7000,None,UNREACHED),('far too long',b'x'*20000,None,UNREACHED),('nothing',b'',None,UNREACHED)]
    for what,text,_,want in cases:
        shop.files.update({'/latest.txt':text,'/Van.exe':was+b'newer'}); n=len(shop.asked); assert look_by_hand(a,shop)==want,what; assert shop.asked[n:]==['/latest.txt'] and beside(a)==['Van.exe'],what
    # The note is ours, and the file is another one.
    shop.files['/latest.txt']=good
    for what,x in (('one byte',was[:5000]+bytes([was[5000]^1])+was[5001:]+b'newer'),('cut off',was),('longer',was+b'newer and newer'),('gone',None)):
        shop.files['/Van.exe']=x; assert look_by_hand(a,shop)==UNREACHED,what; assert beside(a)==['Van.exe'],what
    # All is ours, and it does not run here: no program at all, or one that says another number. It is not asked again today.
    for what,v,x in (('no program','9.9.8',b'MZ'+bytes(5000)),('another number','9.9.9',was)):
        shop.offer(v,x); assert look_by_hand(a,shop)==REFUSED,what; assert (a.base/'ban-moi-loi.txt').read_text().startswith('VAN '+v); n=len(shop.asked); assert look_by_hand(a,shop)==REFUSED and shop.asked[n:]==['/latest.txt'] and beside(a)==['Van.exe'],what
    assert Path(a.exe).read_bytes()==was and not a.spot('RENEW')
    # The next good one is welcome all the same.
    shop.offer(VERSION,was+b'newer'); assert look_by_hand(a,shop)==READY and Path(a.exe).read_bytes()==was+b'newer'; a.wait(lambda:a.offers('RENEW'),'an answer with a button'); a.choose('RENEW'); a.follow(); a.close(); shop.close()
@secret
def test_newer_version_on_a_bad_line(exe):
    """A web that hangs is nobody's problem but its own. The window goes on, and it closes."""
    go=threading.Event(); shop=updates.Shop({'/latest.txt':lambda r:go.wait(20)}); t=time.time(); a=older(exe,shop); assert time.time()-t<4,'slow to open'; a.wait(lambda:shop.asked,'the question'); assert a.ask(23)==ASKING; most=0
    for ch in ' rơi rơi rơi':
        t=time.perf_counter(); a.type(ch); a.ask(5); most=max(most,time.perf_counter()-t)
    assert most<.6,f'{most:.2f}s for a letter'; t=time.time(); a.close(); assert time.time()-t<3; go.set()
    # It breaks off in the middle. The next try gets all of it.
    new=Path(exe).read_bytes()+b'newer'; shop.offer(VERSION,new); whole=shop.files['/Van.exe']
    def half(r): r.send_response(200); r.send_header('Content-Length',str(len(whole))); r.end_headers(); r.wfile.write(whole[:len(whole)//2]); r.close_connection=True
    shop.files['/Van.exe']=half; b=older(exe,shop); assert looks(b)==UNREACHED and beside(b)==['Van.exe']; shop.files['/Van.exe']=whole; assert look_by_hand(b,shop)==READY; b.close()
    # Closed in the middle of the download: nothing is broken, and the next start gets it.
    slow=threading.Event()
    def slowly(r): r.send_response(200); r.send_header('Content-Length',str(len(whole))); r.end_headers(); r.wfile.write(whole[:100000]); r.wfile.flush(); slow.wait(20); r.wfile.write(whole[100000:])
    shop.files['/Van.exe']=slowly; d=older(exe,shop); d.wait(lambda:d.ask(23)==LOADING,'the download'); t=time.time(); d.close(); assert time.time()-t<3 and Path(d.exe).read_bytes()==Path(exe).read_bytes(); slow.set(); shop.files['/Van.exe']=whole; d.launch(); assert looks(d)==READY; d.close(); shop.close()
@secret
def test_newer_version_by_hand(exe):
    """Where VẦN may not replace itself it says so, and whoever does not want to be asked is left alone."""
    shop=updates.Shop(); new=Path(exe).read_bytes()+b'newer'; shop.offer(VERSION,new)
    data.mkdir(exist_ok=True); home=Path(tempfile.mkdtemp(prefix='run-',dir=data)); mine=home/'Van.exe'; mine.write_bytes(Path(exe).read_bytes())
    with open(mine,'rb') as held:                   # nobody can rename it now
        a=App(mine,library(),env={'VAN_TEST_VERSION':'100','VAN_TEST_UPDATE':shop.url+'/latest.txt'},home=home); assert looks(a)==BY_HAND and '/Van.exe' not in shop.asked; a.wait(lambda:a.spot('GET_NEWER'),'the way to the page'); a.snap('newer-by-hand'); a.click('GET_NEWER'); assert beside(a)==['Van.exe']
    a.click('VIEW_MENU'); a.choose('ABOUT'); a.choose('SELF_RENEW'); a.wait(lambda:a.saved()['renew'] is False,'the switch in the file'); a.close()
    n=len(shop.asked); a.launch(); time.sleep(1.2); assert len(shop.asked)==n and a.ask(23)==NOT_LOOKED,shop.asked[n:]
    assert look_by_hand(a,shop)==READY and mine.read_bytes()==new; a.close()
    # On again: it looks at once.
    b=older(exe,shop,{**library(),'renew':False}); time.sleep(.5); n=len(shop.asked); b.click('VIEW_MENU'); b.choose('ABOUT'); b.choose('SELF_RENEW'); b.wait(lambda:b.spot('RENEW'),'the button'); assert len(shop.asked)==n+2; b.until(lambda x:b.saved()['renew'],'the switch'); b.close(); shop.close()
@secret
def test_newer_version_of_the_installed_copy(exe):
    """The one behind the icon renews itself as well, and Windows gets to know about it."""
    env={'VAN_TEST_PROFILE':'6','VAN_TEST_MANY':None}; a=App(exe,library(),env=env); prog=a.tmp/'Programs/VAN/Van.exe'; a.click('VIEW_MENU'); a.choose('SETTLE_IN'); a.wait(lambda:entry(a),'the entry'); a.wait(lambda:a.offers('SETTLED') or (a.tmp/'Desktop/VẦN.lnk').exists(),'the icons'); a.close()
    shop=updates.Shop(); new=Path(exe).read_bytes()+b'newer'; shop.offer(VERSION,new); entry(a,Number=100)
    b=App(prog,home=a.tmp,env={**env,'VAN_TEST_VERSION':'100','VAN_TEST_UPDATE':shop.url+'/latest.txt'}); b.wait(lambda:b.spot('RENEW'),'the button'); assert entry(b)['Number']==100 and prog.read_bytes()==new
    b.click('RENEW'); b.follow(); b.wait(lambda:entry(b)['Number']==updates.number(VERSION),'the new number'); assert entry(b)['DisplayVersion']==VERSION and looks(b)==NEWEST; b.wait(lambda:not list(prog.parent.glob('Van.exe.*')),'the end of the old file'); b.close(); shop.close()
    winreg.DeleteKey(winreg.HKEY_CURRENT_USER,'Software\\VanBloodQA\\'+a.tmp.name)
@secret
def test_publishing(exe):
    """The button of the owner, with a GitHub that is only a dictionary."""
    web={}; calls=[]; out=Path(tempfile.mkdtemp(prefix='run-',dir=data)); body=Path(exe).read_bytes(); page=updates.page(); was=updates.get,updates.gh,updates.OUT
    def get(url,most=60):
        if url not in web: raise urllib.error.HTTPError(url,404,'nothing there',{},None)
        return web[url]
    def gh(*a):
        calls.append(a)
        if a[:2]==('repo','view'): return '{"defaultBranchRef":{"name":"dev"}}'
        assert a[:2]==('release','create') and '--latest' in a and a[a.index('--target')+1]=='dev' and a[a.index('--repo')+1]==updates.repository(),a
        for f in (x for x in a if x.endswith(('.zip','.exe','.txt'))):
            for folder in (page+'/download/',page.replace('/latest','/download/')+a[2]+'/'): web[folder+Path(f).name]=Path(f).read_bytes()
        return ''
    def packed(v,exe=body):
        (out/v).mkdir(exist_ok=True)
        for n,x in (('VAN.zip',b'PK'+v.encode()),('Van.exe',exe),('latest.txt',updates.note_for(v,exe)),('SHA256.txt',b'')): (out/v/n).write_bytes(x)
    def refuses(v,why):
        n=len(calls)
        try: updates.publish(v,lambda s:None)
        except SystemExit as e: assert why in str(e),e; assert len(calls)==n; return
        raise AssertionError(f'{v} went out')
    try:
        updates.get,updates.gh,updates.OUT=get,gh,out; assert updates.online()=='' and updates.packed()=='' and updates.published()==''
        refuses('','Chưa có bản nào'); packed('0.9.10'); packed('0.9.9'); assert updates.packed()=='0.9.10'; said=[]
        assert updates.publish('',said.append)=='0.9.10' and updates.online()=='0.9.10' and updates.published()=='0.9.10' and updates.link() in said[-1] and [x[:3] for x in calls]==[('repo','view',updates.repository()),('release','create','v0.9.10')],calls
        assert get(updates.link())==b'PK0.9.10'; refuses('0.9.10','có bản 0.9.10 rồi'); refuses('0.9.9','có bản 0.9.10 rồi')
        # Something is wrong with the package, or nobody answers.
        packed('1.0.0'); (out/'1.0.0/Van.exe').write_bytes(body+b'x'); refuses('1.0.0','không khớp'); (out/'1.0.0/Van.exe').unlink(); refuses('1.0.0','Chưa có bản nào'); packed('1.0.1'); web.clear(); web[page+'/download/latest.txt']=b'<html>'; refuses('1.0.1','Chưa hỏi được')
    finally: updates.get,updates.gh,updates.OUT=was; shutil.rmtree(out,ignore_errors=True)
def test_what_goes_out(exe):
    """release.py --soat stops a push with a code, the key, or something about this computer, also when a later commit took it back."""
    import release; home=Path(tempfile.mkdtemp(prefix='run-',dir=data)); was=release.ROOT,release.stop,release.say; rows=codes.add([],3); key=os.urandom(32); code=rows[1]['Mã']; said=[]
    class Stopped(Exception): pass
    def stop(s): raise Stopped(s)
    def commit(name,content,mail='1+x@users.noreply.github.com',text='more'):
        p=home/name; p.parent.mkdir(exist_ok=True); p.write_bytes(content); release.git('add','-A','-f'); release.git('-c','user.name=x','-c','user.email='+mail,'commit','-qm',text)
    try:
        release.ROOT,release.stop,release.say=home,stop,said.append; release.git('init','-q','-b','dev'); commit('a.txt','thành phố'.encode()); release.look_through(rows,key); assert '1 tệp' in said[-1],said
        first=release.git('rev-parse','HEAD').decode().strip()
        for why,name,content,more in (('mã số','b.txt',b'for you: '+code.lower().encode(),{}),('mã số','b.bin',codes.plain(code).encode('utf-16-le'),{}),('mã số','b.txt',b'',{'text':'sent '+code}),('khóa ký','b.bin',b'x'+key+b'x',{}),('khóa ký','b.txt',key.hex().upper().encode(),{}),
            ('tên máy','b.txt',socket.gethostname().encode(),{}),('thư mục cá nhân','b.txt',str(Path.home()).encode(),{}),('không được lên mạng','codes/b.txt',b'x',{}),('không được lên mạng','b.exe',b'x',{}),('email','b.txt',b'x',{'mail':'somebody@example.com'})):
            commit(name,content,**more); (home/name).unlink(); commit('c.txt',b'gone again')
            try: release.look_through(rows,key)
            except Stopped as e: assert why in str(e) and code not in str(e),(why,str(e))
            else: raise AssertionError(f'{why} in {name} would have gone out')
            release.git('reset','-q','--hard',first)
        release.look_through(rows,key)
    finally:
        release.ROOT,release.stop,release.say=was
        for p in home.rglob('*'): p.chmod(0o666)             # git writes files that nobody may change
        shutil.rmtree(home,ignore_errors=True)
def test_check(exe):
    """An older VẦN wants to know whether this one runs here: it opens the songs, says yes or no with its exit code, and leaves no trace."""
    number=updates.number(VERSION); home=Path(tempfile.mkdtemp(prefix='run-',dir=data)); base_=home/'VanBlood'; base_.mkdir()
    si=subprocess.STARTUPINFO(); si.dwFlags=subprocess.STARTF_USESHOWWINDOW; si.wShowWindow=0
    def check(n=number): return subprocess.run([str(exe),'/check',str(n)],startupinfo=si,creationflags=0x08000000,timeout=30,capture_output=True,env={**os.environ,'LOCALAPPDATA':str(home)}).returncode
    def seen(): return {x.name:(x.stat().st_mtime_ns,x.read_bytes()) for x in base_.iterdir()}
    songs=json.dumps(library(beat=True),ensure_ascii=False).encode(); (base_/'beat.wav').write_bytes(TRACK); assert check()==0 and check(number+1)==3
    later=codes.plain(codes.make_code(150000)); license=lambda code:json.dumps({'code':code,'since':20000,'seen':20000,'ran':'0.8.0'}).encode()
    for what,files,want in (('songs',{'sessions.json':songs},0),('songs of an older one',{'sessions.json':songs.replace(b'"version": 7',b'"version": 6')},0),('songs of a newer one',{'sessions.json':songs.replace(b'"version": 7',b'"version": 99')},4),
        ('damaged songs without a copy',{'sessions.json':b'{"songs":'},4),('damaged songs and a copy',{'sessions.json':b'{"songs":','previous.json':songs},0),('a code that it does not know',{'sessions.json':songs,'license.json':license(later)},4)):
        for x in ('sessions.json','previous.json','license.json'): (base_/x).unlink(missing_ok=True)
        for x,y in files.items(): (base_/x).write_bytes(y)
        was=seen(); assert check()==want,what; assert seen()==was,what
    if (codes.LIST).exists():
        _,(code,_),(blocked,),_=kept_codes()
        for x in (code,blocked): (base_/'previous.json').unlink(missing_ok=True); (base_/'sessions.json').write_bytes(songs); (base_/'license.json').write_bytes(license(codes.plain(x))); assert check()==0,x[:4]
    shutil.rmtree(home,ignore_errors=True)
def test_error_file(exe):
    a=App(exe,library(),env={'VAN_TEST_LOG':'1'},size=None); log=a.base/'loi.txt'; assert log.read_text().count('\n')==1 and not a.offers('ERROR_FILE'),log.read_text()
    g.PostMessage(a.w,c.WM_APP+4,0,0); assert a.p.wait(10)!=0; text=log.read_text(); assert text.count('\n')>4 and 'exe+' in text,text
    a.launch(); a.wait(lambda:a.offers('ERROR_FILE'),'the offer to look'); assert (a.base/'loi-truoc.txt').read_text()==text; a.close()
    a.launch(); time.sleep(.4); assert not a.offers('ERROR_FILE'); a.close()
def test_closing(exe):
    # While it plays, with a menu open, and right after a letter.
    a=with_beat(exe); a.key(9); a.wait(a.playing,'the beat'); a.close(); a.launch(); a.click('VIEW_MENU'); a.wait(lambda:a.windows('VanPopup'),'a menu'); a.close(); a.launch(); a.caret(1); a.type('!'); a.close()
    assert a.song()['lyrics']==SONG.replace('trời mưa','trời mưa!')
def test_rest(exe):
    """An idle window needs no processor time, a playing one little."""
    a=with_beat(exe,times=TIMES); h=win32api.OpenProcess(0x1000,False,a.p.pid)
    def used(): t=win32process.GetProcessTimes(h); return (t['KernelTime']+t['UserTime'])/1e7
    time.sleep(1.5); t=used(); time.sleep(2.5); t=(used()-t)/2.5; assert t<.02,f'idle {t:.1%}'
    a.key(9); a.wait(a.playing,'the beat'); t=used(); time.sleep(3); t=(used()-t)/3; assert t<.6,f'playing {t:.1%} of one core'; a.close()

def one(name,exe):
    start=time.time(); made.pop(threading.get_ident(),None); error=None
    try: globals()['test_'+name](exe)
    except Exception as e: error=f'{type(e).__name__}: {e} (line {[f.lineno for f in frames(e)]})'
    slow=[]
    for a in made.pop(threading.get_ident(),[]):
        slow+=a.slow
        if error:
            try: a.alive(); a.snap('failed-'+name)
            except Exception: pass
        a.stop()
        if not error: shutil.rmtree(a.tmp,ignore_errors=True)
    print(f'{"FAILED" if error else "ok    "} {name} {time.time()-start:.1f}s'+(f'\n   {error}'+''.join(f'\n   slow before that: {x}' for x in slow) if error else ''),flush=True)
    return not error
def frames(e):
    t=e.__traceback__
    while t:
        if t.tb_frame.f_code.co_filename==__file__ or 'qa' in t.tb_frame.f_code.co_filename: yield type('F',(),{'lineno':t.tb_lineno})
        t=t.tb_next
if __name__=='__main__':
    words=sys.argv[1:]; exe=base/'Van.exe'
    if words and words[0].endswith('.exe'): exe=Path(words.pop(0)).resolve()
    names=[n[5:] for n in list(globals()) if n.startswith('test_') and (not words or any(w in n for w in words))]
    if not (codes.LIST.exists() and updates.KEY.exists()):
        left=[n for n in names if hasattr(globals()['test_'+n],'secret')]; names=[n for n in names if n not in left]
        if left: print(f'Left out, because the folder codes is not here: {", ".join(left)}')
    # Windows looks through a new program before it runs for the first time. That may take half a minute.
    p=subprocess.Popen([str(exe)],creationflags=0x08000004); p.kill(); p.wait(); start=time.time()          # it never really starts
    with ThreadPoolExecutor(max(2,min(6,(os.cpu_count() or 4)//3))) as pool: good=list(pool.map(lambda n:one(n,exe),names))
    print(f'{sum(good)} of {len(good)} passed in {time.time()-start:.0f}s'); sys.exit(not all(good))
