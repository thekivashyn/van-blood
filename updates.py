"""How a new version reaches people who already have VẦN.

  python -X utf8 updates.py              what people get now, and what is packed here
  python -X utf8 updates.py publish      put the newest packed version on GitHub, for everybody

The window "Phát mã VẦN" (codes.py) has a button that does the same as publish.

A release on GitHub has VAN.zip for people, Van.exe for those who have VẦN already, and latest.txt, a short note
about the newest version. Every VẦN looks at that note (van/update.c). It believes the note only when it is signed
with the key in codes/khoa-ky.txt, and Van.exe only when it is the very file that the note describes.

Keep that key like the codes: nobody else may have it, and without it no VẦN out there takes a new version any more."""
import ctypes,hashlib,json,os,re,shutil,subprocess,sys,threading,time,urllib.request
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from pathlib import Path
ROOT=Path(__file__).resolve().parent; HOME=Path(os.environ.get('VAN_CODES') or ROOT/'codes'); KEY=HOME/'khoa-ky.txt'; OUT=ROOT/'release'; QUIET=0x08000000
ABOUT=ROOT/'van/about.blood'
def constant(name): return re.search(rf'const {name}:str = "([^"]*)"',ABOUT.read_text(encoding='utf-8'))[1]
def page(): return constant('RELEASES')                  # …/releases/latest
def repository(): return re.search(r'github\.com/([^/]+/[^/]+)/',page())[1]
def order(v): return tuple(int(x) for x in v.split('.'))
def number(v): a,b,c=order(v); return a*10000+b*100+c
def version_of(exe):
    """What the properties of the file say, see van.rc."""
    return re.search('FileVersion\0'.encode('utf-16-le')+rb'(?:\0\0)?((?:[\d.]\0)+)',exe)[1].decode('utf-16-le')

# ---- The key ---------------------------------------------------------------
# ECDSA with the curve P-256, done by Windows. A private key is 104 bytes: a head of 8, X and Y (the public half), and D.
bcrypt=ctypes.WinDLL('bcrypt'); HEAD=b'ECS2\x20\0\0\0'; PUBLIC=b'ECS1\x20\0\0\0'
def ok(status):
    if status&0xffffffff: raise OSError(f'Windows không ký được: {status&0xffffffff:08x}')
class Pair:
    """A key inside Windows. Without one to begin with it makes a new one."""
    def __init__(s,blob=None):
        s.alg,s.key=ctypes.c_void_p(),ctypes.c_void_p(); ok(bcrypt.BCryptOpenAlgorithmProvider(ctypes.byref(s.alg),ctypes.c_wchar_p('ECDSA_P256'),None,0))
        if blob: ok(bcrypt.BCryptImportKeyPair(s.alg,None,ctypes.c_wchar_p('ECCPRIVATEBLOB' if len(blob)==104 else 'ECCPUBLICBLOB'),ctypes.byref(s.key),blob,len(blob),0))
        else: ok(bcrypt.BCryptGenerateKeyPair(s.alg,ctypes.byref(s.key),256,0)); ok(bcrypt.BCryptFinalizeKeyPair(s.key,0))
    def blob(s):
        out,n=ctypes.create_string_buffer(104),ctypes.c_ulong(); ok(bcrypt.BCryptExportKey(s.key,None,ctypes.c_wchar_p('ECCPRIVATEBLOB'),out,104,ctypes.byref(n),0)); return out.raw[:n.value]
    def sign(s,data):
        out,n=ctypes.create_string_buffer(64),ctypes.c_ulong(); ok(bcrypt.BCryptSignHash(s.key,None,hashlib.sha256(data).digest(),32,out,64,ctypes.byref(n),0)); return out.raw[:n.value]
    def signed(s,data,sign): return bcrypt.BCryptVerifySignature(s.key,None,hashlib.sha256(data).digest(),32,sign,len(sign),0)==0
    def __del__(s):
        if s.key: bcrypt.BCryptDestroyKey(s.key)
        if s.alg: bcrypt.BCryptCloseAlgorithmProvider(s.alg,0)
def private():
    m=re.search(r'\b[0-9a-f]{208}\b',KEY.read_text(encoding='utf-8-sig')) if KEY.exists() else None
    if not m: raise SystemExit('Không thấy khóa ký bản mới (codes/khoa-ky.txt). Lấy lại từ bản sao của thư mục codes. Đừng tạo khóa khác: các bản VẦN đã phát chỉ nhận khóa này.')
    return bytes.fromhex(m[0])
def make_key():
    if KEY.exists(): raise SystemExit('Đã có khóa rồi.')
    HOME.mkdir(exist_ok=True); blob=Pair().blob(); assert len(blob)==104 and blob[:8]==HEAD
    KEY.write_text('KHÓA KÝ BẢN MỚI CỦA VẦN. Bí mật, không gửi cho ai, không đưa lên mạng.\nVẦN trên máy mọi người chỉ nhận bản mới được ký bằng khóa này. Mất nó thì không gửi bản mới cho họ được nữa,\nnên hãy chép cả thư mục codes ra một chỗ khác.\n\n'+blob.hex()+'\n',encoding='utf-8-sig')
def public(): return private()[8:72]
def believed():
    """The public half that van/update.c carries."""
    s=(ROOT/'van/update.c').read_text(encoding='utf-8'); return bytes(int(x,16) for x in re.findall(r'0x([0-9a-f]{2})',re.search(r'signer\[64\]=\{(.*?)\}',s,re.S)[1]))

# ---- The note about the newest version -------------------------------------
def note(v,exe,url,key=None):
    """Lines of a name and a value. VẦN skips names that it does not know, so more can be added. The last line signs the rest."""
    s=f'VAN\nversion {v}\nsize {len(exe)}\nsha256 {hashlib.sha256(exe).hexdigest()}\nfile {url}\n'.encode(); return s+b'sign '+(key or Pair(private())).sign(s).hex().encode()+b'\n'
def read_note(data):
    """What a note says, or None when it is not signed by us."""
    m=re.fullmatch(rb'(VAN\n(?:[^\n]+\n)*)sign ([0-9a-f]{128})\n',data)
    if not m or not Pair(PUBLIC+believed()).signed(m[1],bytes.fromhex(m[2].decode())): return None
    return dict(x.split(' ',1) for x in m[1].decode().splitlines()[1:])
def note_for(v,exe): return note(v,exe,f'https://github.com/{repository()}/releases/download/v{v}/Van.exe')

# ---- On GitHub -------------------------------------------------------------
def get(url,most=60):
    with urllib.request.urlopen(urllib.request.Request(url,headers={'User-Agent':'VAN','Cache-Control':'no-cache'}),timeout=most) as r: return r.read()
def online():
    """The version that people get now, '' when there is none, None without an answer."""
    try: found=read_note(get(page()+'/download/latest.txt',15)); return found['version'] if found else None
    except urllib.error.HTTPError as e: return '' if e.code==404 else None
    except (OSError,ValueError): return None
def packed():
    """The newest version in release/ that can go out, or ''."""
    return max((p.parent.name for p in OUT.glob('*/latest.txt') if re.fullmatch(r'\d+\.\d+\.\d+',p.parent.name)),key=order,default='')
def before(v):
    """The program that people had before this version, as they have it. The first ones could not update themselves."""
    return max((p for p in OUT.glob('*/Van.exe') if re.fullmatch(r'\d+\.\d+\.\d+',p.parent.name) and (0,9,0)<=order(p.parent.name)<order(v)),key=lambda p:order(p.parent.name),default=None)
def published(): return max((p.parent.name for p in OUT.glob('*/da-phat-hanh.txt')),key=order,default='')     # as far as this computer knows
def link(): return page()+'/download/VAN.zip'            # always the newest version
def changes(v):
    part=re.search(rf'^## {re.escape(v)}[^\n]*\n(.*?)(?=^## |\Z)',(ROOT/'CHANGELOG.md').read_text(encoding='utf-8'),re.M|re.S); return part[1].strip() if part else ''
def gh(*a):
    tool=os.environ.get('VAN_GH') or shutil.which('gh') or r'C:\Program Files\GitHub CLI\gh.exe'
    try: p=subprocess.run([tool,*a],cwd=ROOT,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,creationflags=QUIET)
    except FileNotFoundError: raise SystemExit('Chưa có công cụ GitHub (gh) trên máy này.')
    out=p.stdout.decode('utf-8','replace').strip()
    if p.returncode: raise SystemExit(f'GitHub không nhận: {out[-600:]}')
    return out
def publish(v='',say=print):
    """Everybody gets this version from now on. There is no way back but a newer one."""
    v=v or packed(); place=OUT/v; files=[place/n for n in ('VAN.zip','Van.exe','latest.txt','SHA256.txt')]
    if not v or not all(f.exists() for f in files): raise SystemExit('Chưa có bản nào đóng gói xong. Chạy release.py trước.')
    if believed()!=public(): raise SystemExit('Khóa ký trong codes/khoa-ky.txt không phải khóa mà VẦN nhận.')
    said=read_note((place/'latest.txt').read_bytes()); exe=(place/'Van.exe').read_bytes()
    if not said or said['version']!=v or said['sha256']!=hashlib.sha256(exe).hexdigest() or int(said['size'])!=len(exe): raise SystemExit(f'Gói {v} không khớp với chữ ký của nó. Đóng gói lại bằng release.py.')
    now=online()
    if now is None: raise SystemExit('Chưa hỏi được GitHub. Xem lại mạng rồi thử lần nữa.')
    if now and order(now)>=order(v): raise SystemExit(f'Mọi người đã có bản {now} rồi. Bản sau phải có số lớn hơn.')
    text=place/'co-gi-moi.md'; text.write_text(f'{changes(v)}\n\nNgười mới: tải **VAN.zip**, giải nén rồi mở Van.exe. Ai đang dùng VẦN từ bản 0.9 thì không phải làm gì, app tự lên bản này.\n',encoding='utf-8',newline='\n')
    say(f'Đang đưa VẦN {v} lên GitHub'); gh('release','create',f'v{v}',*map(str,files),'--repo',repository(),'--target',branch(),'--title',f'VẦN {v}','--notes-file',str(text),'--latest')
    say('Đang xem lại như một người tải về'); end=time.time()+90
    while True:           # the web needs a moment to notice
        try:
            if online()==v and hashlib.sha256(get(said['file'])).hexdigest()==said['sha256'] and get(link())==files[0].read_bytes(): break
        except (OSError,ValueError): pass
        if time.time()>end: raise SystemExit(f'Đã đưa bản {v} lên, nhưng tải thử chưa được. Mở trang này xem: {page()}')
        time.sleep(3)
    (place/'da-phat-hanh.txt').write_text(time.strftime('%d/%m/%Y %H:%M'),encoding='utf-8'); say(f'Xong. Ai đang dùng VẦN sẽ tự lên {v}. Link tải cho người mới: {link()}'); return v
def branch(): return json.loads(gh('repo','view',repository(),'--json','defaultBranchRef'))['defaultBranchRef']['name']

# ---- A place like that for tests -------------------------------------------
class Shop:
    """A web server on this computer. files: path -> bytes, or a function that gets the request and answers by itself."""
    def __init__(s,files=None):
        s.files=files or {}; s.asked=[]
        class Answer(BaseHTTPRequestHandler):
            def do_GET(r):
                s.asked.append(r.path); x=s.files.get(r.path)
                try:
                    if callable(x): x(r); return
                    r.send_response(200 if x is not None else 404); r.send_header('Content-Length',str(len(x or b''))); r.end_headers(); r.wfile.write(x or b'')
                except OSError: pass                 # it hung up
            def log_message(r,*a): pass
        s.server=ThreadingHTTPServer(('127.0.0.1',0),Answer); s.server.daemon_threads=True; s.url=f'http://127.0.0.1:{s.server.server_port}'; threading.Thread(target=s.server.serve_forever,daemon=True).start()
    def offer(s,v,exe,key=None): s.files['/Van.exe']=exe; s.files['/latest.txt']=note(v,exe,s.url+'/Van.exe',key)
    def close(s): s.server.shutdown(); s.server.server_close()

def main(a):
    if a==['publish']: publish()
    elif not a:
        now=online(); print('Mọi người đang nhận:',now or ('chưa có bản nào' if now=='' else 'không hỏi được')); print('Đã đóng gói ở đây:',packed() or 'chưa có')
    else: sys.exit(__doc__)
if __name__=='__main__': main(sys.argv[1:])
