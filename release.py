"""Make a release of VẦN: one zip to hand to people.

  python -X utf8 release.py              build, test, check and pack the version that the files name
  python -X utf8 release.py 0.9.0        first give VẦN this number everywhere
  python -X utf8 release.py --lai        pack the same version again, as long as nobody has it yet
  python -X utf8 release.py --soat       does the next git push carry anything secret?

Everything ends in release/<version>: VAN.zip for people, Van.exe and latest.txt for every VẦN that updates
itself, their SHA-256, the source code of that day, and van.map, which tells what an address in somebody's error
file (loi.txt) means. The new program also takes the place of Van.exe here. Nobody else gets anything before the
owner publishes it: with the button in "Phát mã VẦN", or updates.py publish.
codes/ never leaves this folder: the last step before packing looks for codes in every file that goes out."""
import hashlib,os,re,shutil,socket,subprocess,sys,time,zipfile
from concurrent.futures import ThreadPoolExecutor
from datetime import date
from pathlib import Path
import codes,updates
ROOT=Path(__file__).resolve().parent; VAN=ROOT/'van'; OUT=ROOT/'release'; NEW=ROOT/'Van-moi.exe'
QUIET=0x08000000                              # no console windows
# Every place that names the version: file, pattern, and how the number is written there.
dots=lambda v:v; commas=lambda v:v.replace('.',',')+',0'; number=lambda v:str(int(v.split('.')[0])*10000+int(v.split('.')[1])*100+int(v.split('.')[2]))
PLACES=[(VAN/'about.blood',r'(const VERSION:str = ")([^"]+)',dots),(VAN/'about.blood',r'(const VERSION_NUMBER:i32 = )(\d+)',number),(VAN/'package.blood',r'(version: ")([^"]+)',dots),
    (VAN/'van.rc',r'(FILEVERSION )([\d,]+)',commas),(VAN/'van.rc',r'(PRODUCTVERSION )([\d,]+)',commas),(VAN/'van.rc',r'(VALUE "FileVersion", ")([^"]+)',dots),(VAN/'van.rc',r'(VALUE "ProductVersion", ")([^"]+)',dots)]
def stop(s): print('\nDỪNG: '+s); sys.exit(1)
def say(s): print(f'- {s}',flush=True)
def version_now(): return re.search(PLACES[0][1],PLACES[0][0].read_text(encoding='utf-8'))[2]
def rename_version(v):
    for path,pattern,write in PLACES:
        s=path.read_text(encoding='utf-8'); new,n=re.subn(pattern,lambda m:m[1]+write(v),s)
        if n!=1: stop(f'{path.name}: tìm thấy {n} chỗ ghi số bản, đáng lẽ phải có một')
        path.write_text(new,encoding='utf-8',newline='\n')
def check_version(v):
    for path,pattern,write in PLACES:
        m=re.search(pattern,path.read_text(encoding='utf-8'))
        if not m or m[2]!=write(v): stop(f'{path.name} ghi {m and m[2]}, không khớp bản {v}. Chạy: release.py {v}')
    log=ROOT/'CHANGELOG.md'; s=log.read_text(encoding='utf-8')
    part=re.search(rf'^## {re.escape(v)}[^\n]*\n(.*?)(?=^## |\Z)',s,re.M|re.S)
    if not part or 'Viết ở đây' in part[1] or not part[1].strip():
        if not part: log.write_text(s.replace('\n## ',f'\n## {v}, {date.today():%d/%m/%Y}\n\n- Viết ở đây những gì thay đổi.\n\n## ',1),encoding='utf-8',newline='\n')
        stop(f'chưa có gì về bản {v} trong CHANGELOG.md. Viết vào đó, và viết phần người dùng cần biết vào news() trong van/about.blood, rồi chạy lại release.py')
    news=re.search(r'fn news\(\).*?\n\] \}',(VAN/'about.blood').read_text(encoding='utf-8'),re.S)[0]
    for old in OUT.glob('*/ma-nguon-*.zip'):
        if old.parent.name!=v and zipfile.ZipFile(old).read('van/about.blood').decode().count(news): stop(f'phần "Có gì mới" vẫn y như bản {old.parent.name}. Sửa news() trong van/about.blood')
def run(what,*a,**k):
    t=time.time(); p=subprocess.run([str(x) for x in a],cwd=ROOT,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,creationflags=QUIET,**k); out=p.stdout.decode('utf-8','replace')
    if p.returncode: print('\n'.join(x for x in out.splitlines() if not x.startswith('ok '))[-3500:]); stop(f'{what} không xong')
    say(f'{what}: xong sau {time.time()-t:.0f} giây'); return out
def git(*a,give=None):
    p=subprocess.run(['git','-c','core.quotepath=off',*a],cwd=ROOT,input=give,stdout=subprocess.PIPE,stderr=subprocess.PIPE,creationflags=QUIET)
    if p.returncode: stop('git: '+p.stderr.decode('utf-8','replace').strip()[-400:])
    return p.stdout
def sources():
    """The files of the project as the repository has them. .gitignore keeps the rest out, codes/ above all."""
    for name in sorted(git('ls-files','-co','--exclude-standard','-z').decode().split('\0')):
        if name and (ROOT/name).exists(): yield name,(ROOT/name).read_bytes()
def outgoing():
    """Every file in every commit that the next push would show to everybody, whatever happened to it later."""
    names=dict(line.split(' ',1) for line in git('rev-list','--objects','--branches','--not','--remotes').decode().splitlines() if ' ' in line)
    kinds=[x.split() for x in git('cat-file','--batch-check',give='\n'.join(names).encode()).decode().splitlines()]
    for sha,kind,_ in kinds:
        if kind=='blob': yield names[sha],git('cat-file','blob',sha)
def look_through(rows=None,key=None):
    rows=rows or codes.read(); files=list(outgoing()); secret(files,rows,key)
    for name,_ in files:
        if re.match(r'(codes|release|\.tools|qa-data)/',name) or name.endswith(('.lnk','.exe','.map')) or name=='CLAUDE.local.md': stop(f'{name} không được lên mạng')
    who=set(git('log','--branches','--not','--remotes','--format=%ae%n%ce').decode().split())
    for x in who:
        if not x.endswith('noreply.github.com'): stop('một commit mang địa chỉ email thật')
    secret([('Lời ghi của commit',git('log','--branches','--not','--remotes','--format=%B'))],rows,key); say(f'Sắp lên mạng: {len(files)} tệp, không có mã, khóa ký, tên máy hay email')
def crlf(path): return b'\xef\xbb\xbf'+path.read_text(encoding='utf-8-sig').replace('{version}',version_now()).replace('\n','\r\n').encode()
def parcel():
    """What people get. Plain names, because some programs garble other letters inside a zip."""
    tools=ROOT/'.tools'; yield 'Van.exe',NEW.read_bytes(); yield 'Huong dan.txt',crlf(ROOT/'docs/Huong dan.txt'); g='Giay phep/'
    yield g+'Nguon va giay phep.txt',crlf(ROOT/'docs/Nguon va giay phep.txt'); yield g+'Kho van.txt',crlf(ROOT/'rhymes/kho-van.txt'); yield g+'Be Vietnam Pro, OFL.txt',(VAN/'fonts/OFL.txt').read_bytes()
    for name in ('LICENSE','THIRD-PARTY-NOTICES.md','UNICODE-LICENSE.txt'): yield f'{g}Blood/{name}',(tools/name).read_bytes()
def secret(files,rows,key=None):
    """Codes in plain text, and names of this computer, have no business in anything that goes out."""
    key=key or updates.private()[72:]; known={codes.plain(r['Mã']):r['Số'] for r in rows}; four=f'[{codes.SYMBOLS}]{{4}}'; shape=re.compile(f'(?=({four}(?:[ -]?{four}){{3}}))'.encode())
    for name,data in files:
        if key in data or key.hex().encode() in data.lower(): stop(f'{name} có khóa ký. Không đóng gói.')
        flat=data.replace(b'\0',b'').upper()           # texts of Windows have a zero after every letter
        for m in shape.finditer(flat):
            code=re.sub('[ -]','',m[1].decode())
            if code in known: stop(f'{name} có mã số {known[code]}. Không đóng gói.')
        for what,x in (('tên máy',socket.gethostname()),('thư mục cá nhân',str(Path.home())),('thư mục cá nhân',Path.home().as_posix())):
            if x.upper().encode() in flat: stop(f'{name} có {what}. Không đóng gói.')
def pack(path,files):
    with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for name,data in files: z.writestr(name,data)
def scan(path):
    found=sorted(Path(os.environ['ProgramData']).glob('Microsoft/Windows Defender/Platform/*/MpCmdRun.exe'))+[Path(os.environ['ProgramFiles'])/'Windows Defender/MpCmdRun.exe']
    tool=next((x for x in reversed(found) if x.exists()),None)
    if not tool: say('Windows Defender: không có trên máy này, bỏ qua'); return
    t=time.time(); p=subprocess.run([str(tool),'-Scan','-ScanType','3','-File',str(path),'-DisableRemediation'],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,creationflags=QUIET); out=p.stdout.decode('utf-8','replace')
    if 'no threats' in out.lower(): say(f'Windows Defender: không thấy gì đáng ngờ, xem {time.time()-t:.0f} giây')
    elif p.returncode==2 and 'found' in out.lower(): print(out[-800:]); stop('Windows Defender báo có vấn đề')
    else: say(f'Windows Defender: không quét được ({out.strip()[-120:]})')
def settle():
    """The new program becomes Van.exe here. One that runs keeps its file under another name."""
    here=ROOT/'Van.exe'; old=ROOT/'Van-cu.exe'
    try: old.unlink(missing_ok=True)
    except OSError: pass
    try: os.replace(NEW,here); return
    except OSError: pass
    if old.exists(): say('Van.exe và Van-cu.exe đều đang mở nên chưa thay được. Đóng VẦN rồi lấy Van.exe trong gói zip ra thay'); return
    os.rename(here,old); os.replace(NEW,here); say('Van.exe đang mở nên tạm đổi tên thành Van-cu.exe. Mở Van.exe mới là bản cũ tự lưu rồi đóng.')

def main(a):
    again='--lai' in a; a=[x for x in a if x!='--lai']
    if a:
        if not re.fullmatch(r'\d+\.\d{1,2}\.\d{1,2}',a[0]): sys.exit(__doc__)
        rename_version(a[0])
    v=version_now(); check_version(v); place=OUT/v; print(f'VẦN {v}')
    out_there=updates.online() or updates.published()
    if out_there and updates.order(out_there)>=updates.order(v): stop(f'mọi người đã có bản {out_there} rồi, bản này phải có số lớn hơn')
    if ((place/'VAN.zip').exists() or (place/f'VAN-{v}.zip').exists()) and not again: stop(f'bản {v} đã đóng gói rồi. Đã gửi cho ai thì tăng số bản lên, ví dụ: release.py {v[:v.rindex(".")+1]}{int(v[v.rindex(".")+1:])+1}. Chưa gửi ai thì thêm --lai')
    rows=codes.read()
    if not rows: stop('chưa có codes/codes.csv. Tạo mã: python codes.py new 1000')
    if updates.believed()!=updates.public(): stop('khóa ký trong codes/khoa-ky.txt không phải khóa mà van/update.c nhận. Đừng đổi khóa trong update.c: người đang dùng sẽ không lên bản mới được nữa')
    codes.write_table(rows); say(f'{len(rows)} mã, còn {len(codes.free(rows))} mã dùng mãi và {len(codes.free(rows,True))} mã dùng thử chưa đưa ai')
    run('Kiểm tra, thử từng phần, dựng','powershell','-NoProfile','-ExecutionPolicy','Bypass','-File',ROOT/'build.ps1','-OutputName',NEW.name)
    gift=list(parcel()); source=list(sources())
    with ThreadPoolExecutor() as pool:                # these do not wait for each other
        tests=pool.submit(run,'Thử cả chương trình như người dùng',sys.executable,'-X','utf8',ROOT/'qa.py',NEW); checked=pool.submit(codes.check,NEW,codes.TABLE.read_bytes()); clean=pool.submit(secret,gift+source,rows)
        clean.result(); say('Gói gửi đi không có mã, không có tên máy')
        if checked.result(): stop('; '.join(checked.result()))
        say('Chương trình nhận đủ mã và không lộ mã nào'); out=tests.result()
    say(f'{out.strip().splitlines()[-1]}')
    before=updates.before(v); out=run('Thử như người vừa tải về, và người đang có '+(f'bản {before.parent.name}' if before else 'bản cũ'),sys.executable,'-X','utf8',ROOT/'firstrun.py',NEW)
    say(out.strip().splitlines()[-1]); exe=NEW.read_bytes(); assert updates.version_of(exe)==v
    place.mkdir(parents=True,exist_ok=True); z=place/'VAN.zip'; pack(z,gift); pack(place/f'ma-nguon-{v}.zip',source); shutil.copy(VAN/'van.map',place/'van.map'); (place/'Van.exe').write_bytes(exe); (place/'latest.txt').write_bytes(updates.note_for(v,exe))
    (place/'SHA256.txt').write_text(''.join(f'{hashlib.sha256((place/n).read_bytes()).hexdigest()}  {n}\n' for n in ('VAN.zip','Van.exe')),encoding='utf-8',newline='\n')
    scan(place); settle(); print(f'\nXONG, bản {v} nằm trong {place}. Chưa ai nhận được cho tới khi bấm Phát hành trong cửa sổ "Phát mã VẦN".')
if __name__=='__main__':
    if sys.argv[1:]==['--soat']: look_through(); sys.exit()
    try: main(sys.argv[1:])
    finally: NEW.unlink(missing_ok=True)
