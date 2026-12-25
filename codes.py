"""Activation codes for VẦN. Without a command it opens the window that hands them out.

  python codes.py                      the window (the shortcut "Phát mã VẦN" does the same)
  python codes.py give "Tên" [thử]     take the next free code for somebody and print the message
  python codes.py new 500 [days]       add codes; days makes them trial codes. A new build has to follow
  python codes.py table                write van/codes.bin from the list again
  python codes.py check Van.exe        does this program know every code, and does it keep them secret?
  python codes.py stats

codes/codes.csv is the only place that has the codes in plain text. Whoever gets that file can hand
out codes: it never goes into a release, a chat or a repository. The program only carries a proof of
every code (van/codes.bin), made with a slow one-way function, so nobody can read codes out of it.

A code is 16 symbols: 4 for its number, 11 random ones and 1 that catches typing mistakes."""
import csv,hashlib,io,os,queue,secrets,struct,sys,threading
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime
from pathlib import Path
import updates
ROOT=Path(__file__).resolve().parent; HOME=Path(os.environ.get('VAN_CODES') or ROOT/'codes'); LIST=HOME/'codes.csv'; WORDS=HOME/'tin-nhan.txt'; TABLE=ROOT/'van/codes.bin'
# No vowels and no D or W, so that no Vietnamese keyboard turns a code into something else, and
# nothing that looks like something else. license.blood and codes.c have the same values.
SYMBOLS='23456789CFHJKMNPRTVX'; SALT='VẦN 2026'.encode(); ROUNDS=60000; MOST=20**4; STEP,START=61813,27183
COLUMNS=['Số','Mã','Loại','Đưa cho','Ngày đưa','Khóa']
FOREVER='Dùng mãi'
MESSAGE='Mã VẦN của bạn: {mã}\nMở VẦN rồi dán mã này vào là viết được luôn.\n'
WITH_LINK='Mã VẦN của bạn: {mã}\nTải VẦN: {link}\nGiải nén, mở Van.exe rồi dán mã này vào là viết được luôn.\n'      # as soon as there is something to download

def last_symbol(s):
    """Luhn's check for 20 symbols: finds every wrong symbol and nearly every pair in the wrong order."""
    total=0
    for i,c in enumerate(reversed(s)):
        v=SYMBOLS.index(c)*(2 if i%2==0 else 1); total+=v//20+v%20
    return SYMBOLS[-total%20]
def make_code(number):
    v=(number*STEP+START)%MOST; head=''.join(SYMBOLS[v//20**k%20] for k in (3,2,1,0)); s=head+''.join(secrets.choice(SYMBOLS) for _ in range(11))
    return s+last_symbol(s)
def number_of(code):
    v=0
    for c in code[:4]: v=v*20+SYMBOLS.index(c)
    return (v-START)*pow(STEP,-1,MOST)%MOST
def plain(code): return code.replace('-','')
def dashed(code): return '-'.join(code[i:i+4] for i in range(0,16,4))
def proof(code): return hashlib.pbkdf2_hmac('sha256',plain(code).encode(),SALT,ROUNDS,8)
def kind(days): return f'Dùng thử {days} ngày' if days else FOREVER
def days_of(row): return 0 if row['Loại']==FOREVER else int(''.join(c for c in row['Loại'] if c.isdigit()))

def read():
    if not LIST.exists(): return []
    rows=list(csv.DictReader(io.StringIO(LIST.read_text(encoding='utf-8-sig'))))
    for i,r in enumerate(rows):
        code=plain(r['Mã'])
        if int(r['Số'])!=i+1 or len(code)!=16 or number_of(code)!=i or last_symbol(code[:15])!=code[15]: raise SystemExit(f'codes.csv, số {i+1}: dòng này bị sửa sai hoặc bị thiếu. Bản lưu ngay trước đó là codes-truoc.csv.')
    return rows
def write(rows):
    """The new list is complete before it takes the place of the old one, which stays as codes-truoc.csv."""
    HOME.mkdir(exist_ok=True); out=io.StringIO(newline=''); w=csv.DictWriter(out,COLUMNS); w.writeheader(); w.writerows(rows)
    new=HOME/'codes-moi.csv'
    with open(new,'wb') as f: f.write(b'\xef\xbb\xbf'+out.getvalue().encode()); f.flush(); os.fsync(f.fileno())
    if LIST.exists(): (HOME/'codes-truoc.csv').write_bytes(LIST.read_bytes())
    os.replace(new,LIST)
def table(rows):
    """Count, batches as (first number, count, days or 0), then 8 bytes for every code. A blocked code has none."""
    batches=[]
    for i,r in enumerate(rows):
        d=days_of(r)
        if batches and batches[-1][2]==d: batches[-1][1]+=1
        else: batches.append([i,1,d])
    with ThreadPoolExecutor() as pool: proofs=list(pool.map(lambda r:bytes(8) if r['Khóa'].strip() else proof(r['Mã']),rows))
    return struct.pack('<II',len(rows),len(batches))+b''.join(struct.pack('<III',*b) for b in batches)+b''.join(proofs)
def proofs_in(data):
    n,b=struct.unpack_from('<II',data); at=8+12*b; return [data[at+8*i:at+8*i+8] for i in range(n)]
def write_table(rows):
    new=table(rows)
    if TABLE.exists():
        # Codes that people already have must go on working.
        old,now=proofs_in(TABLE.read_bytes()),proofs_in(new)
        lost=[i for i,p in enumerate(old) if i>=len(now) or (now[i]!=p and any(now[i]) and any(p))]
        if lost: raise SystemExit(f'Danh sách thiếu hoặc khác {len(lost)} mã đã phát hành (số {lost[0]+1} trước tiên). Không ghi đè, hãy tìm lại đúng codes.csv.')
    TABLE.write_bytes(new); return len(rows)
def free(rows,trial=False): return [r for r in rows if not r['Đưa cho'].strip() and not r['Khóa'].strip() and bool(days_of(r))==trial]
def add(rows,count,days=0):
    if len(rows)+count>MOST: raise SystemExit(f'Nhiều nhất là {MOST} mã')
    return rows+[dict(zip(COLUMNS,(str(i+1),dashed(make_code(i)),kind(days),'','',''))) for i in range(len(rows),len(rows)+count)]
def words(): return WORDS.read_text(encoding='utf-8-sig') if WORDS.exists() else WITH_LINK if updates.published() else MESSAGE
def message(row):
    text=words()
    if days_of(row): text=text.replace('Mã VẦN',f'Mã VẦN dùng thử {days_of(row)} ngày',1)
    return text.replace('{mã}',row['Mã']).replace('{link}',updates.link()).strip()
def give(name,trial=False):
    rows=read(); left=free(rows,trial)
    if not left: raise SystemExit('Hết mã loại này. Tạo thêm: python codes.py new 500')
    left[0]['Đưa cho']=name.strip() or 'Chưa ghi tên'; left[0]['Ngày đưa']=datetime.now().strftime('%d/%m/%Y %H:%M'); write(rows); return left[0]
def check(exe,made=None):
    """The program must hold exactly this table, and none of the codes themselves. made: the table, when it is known."""
    data=Path(exe).read_bytes(); rows=read(); problems=[]
    if (made or table(rows)) not in data: problems.append('bảng mã trong chương trình khác với codes.csv, cần chạy "codes.py table" rồi build lại')
    seen=[r['Số'] for r in rows if plain(r['Mã']).encode() in data or r['Mã'].encode() in data or plain(r['Mã']).encode('utf-16le') in data]
    if seen: problems.append(f'LỘ MÃ trong chương trình: số {seen[:5]}')
    return problems

# ---- The window ------------------------------------------------------------
def window():
    import ctypes,tkinter as tk
    from tkinter import ttk,messagebox
    try: ctypes.windll.shcore.SetProcessDpiAwareness(1); ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID('van.codes')
    except Exception: pass
    INK,PAPER,TILE,WHITE,MUTED,GOLD,RED='#0c0d11','#14151b','#1e2028','#f5f5f7','#9ea2af','#ffd351','#ff8a7a'
    top=tk.Tk(); top.title('Phát mã VẦN'); top.configure(bg=INK); k=top.winfo_fpixels('1i')/96; px=lambda n:round(n*k); top.geometry(f'{px(860)}x{px(680)}'); top.minsize(px(720),px(520))
    if (ROOT/'van/van.ico').exists(): top.iconbitmap(str(ROOT/'van/van.ico'))
    face=lambda size,bold=False:('Segoe UI',size,'bold' if bold else 'normal')
    def label(parent,text='',size=10,color=WHITE,bold=False,**more): return tk.Label(parent,text=text,font=face(size,bold),fg=color,bg=parent['bg'],**more)
    def button(parent,text,act,gold=False):
        b=tk.Label(parent,text=text,font=face(11,True),fg=INK if gold else WHITE,bg=GOLD if gold else TILE,padx=px(16),pady=px(9),cursor='hand2')
        b.bind('<Button-1>',lambda e:act()); b.bind('<Enter>',lambda e:b.configure(bg='#ffe28c' if gold else '#343743')); b.bind('<Leave>',lambda e:b.configure(bg=GOLD if gold else TILE)); return b
    def entry(parent,**more): return tk.Entry(parent,font=face(12),bg=TILE,fg=WHITE,insertbackground=GOLD,relief='flat',highlightthickness=1,highlightbackground='#282a33',highlightcolor=GOLD,**more)
    # What everybody has, and a button when there is something newer here.
    strip=tk.Frame(top,bg=PAPER); told=label(strip,'',10,MUTED,justify='left',anchor='w'); told.pack(side='left',padx=px(18),pady=px(10)); deeds=tk.Frame(strip,bg=PAPER); deeds.pack(side='right',padx=px(10)); news=queue.Queue()
    head=tk.Frame(top,bg=INK); head.pack(fill='x',padx=px(24),pady=(px(20),px(10)))
    label(head,'Phát mã VẦN',18,bold=True).pack(side='left'); stock=label(head,'',10,MUTED); stock.pack(side='right')
    card=tk.Frame(top,bg=PAPER); card.pack(fill='x',padx=px(24)); line=tk.Frame(card,bg=PAPER); line.pack(fill='x',padx=px(18),pady=(px(16),px(8)))
    label(line,'Đưa cho',11,MUTED).pack(side='left'); name=entry(line); name.pack(side='left',fill='x',expand=True,padx=px(12),ipady=px(7))
    shown=label(card,'Gõ tên người nhận (có thể bỏ trống), rồi lấy mã.',11,MUTED,justify='left',anchor='w'); shown.pack(fill='x',padx=px(18),pady=(px(4),px(16)))
    bar=tk.Frame(top,bg=INK); bar.pack(fill='x',padx=px(24),pady=(px(18),px(8))); label(bar,'Đã đưa',12,bold=True).pack(side='left'); find=entry(bar,width=26); find.pack(side='right',ipady=px(5)); label(bar,'Tìm',10,MUTED).pack(side='right',padx=px(10))
    style=ttk.Style(top); style.theme_use('clam'); style.configure('T.Treeview',background=PAPER,fieldbackground=PAPER,foreground=WHITE,rowheight=px(32),borderwidth=0,font=face(10)); style.configure('T.Treeview.Heading',background=INK,foreground=MUTED,relief='flat',font=face(9)); style.map('T.Treeview',background=[('selected','#3a3220')],foreground=[('selected',GOLD)]); style.map('T.Treeview.Heading',background=[('active',INK)])
    style.layout('T.Treeview',[('Treeview.treearea',{'sticky':'nswe'})])
    grid=ttk.Treeview(top,columns=COLUMNS[1:5],show='headings',style='T.Treeview',selectmode='browse'); grid.pack(fill='both',expand=True,padx=px(24)); grid.tag_configure('off',foreground='#6d7180')
    for col,wide in zip(COLUMNS[1:5],(230,170,210,150)): grid.heading(col,text=col,anchor='w'); grid.column(col,width=px(wide),anchor='w')
    foot=tk.Frame(top,bg=INK); foot.pack(fill='x',padx=px(24),pady=px(12)); label(foot,'Nhấn đúp để chép lại tin nhắn. Bấm chuột phải để sửa tên, thu hồi hoặc khóa mã.',9,MUTED).pack(side='left')
    own=label(foot,'Sửa lời nhắn',9,GOLD,cursor='hand2'); own.pack(side='right'); own.bind('<Button-1>',lambda e:edit_words())
    def edit_words():
        if not WORDS.exists(): HOME.mkdir(exist_ok=True); WORDS.write_text(words(),encoding='utf-8-sig')
        os.startfile(WORDS); tell('Sửa xong nhớ lưu tệp. Chỗ {mã} sẽ được thay bằng mã thật, chỗ {link} bằng link tải.')
    def copy(row): clip(message(row))
    def clip(text): top.clipboard_clear(); top.clipboard_append(text); top.update()
    def tell(text,color=GOLD): shown.configure(text=text,fg=color)
    def refresh(*_):
        rows=read(); word=find.get().strip().lower(); grid.delete(*grid.get_children())
        stock.configure(text=f'Còn {len(free(rows)):,} mã dùng mãi  ·  {len(free(rows,True)):,} mã dùng thử'.replace(',','.'))
        given=[r for r in rows if r['Đưa cho'].strip() or r['Khóa'].strip()]; when=lambda r:(datetime.strptime(r['Ngày đưa'],'%d/%m/%Y %H:%M') if r['Ngày đưa'] else datetime.min,int(r['Số']))
        for r in sorted(given,key=when,reverse=True):
            if word in ' '.join(r.values()).lower() or word in plain(r['Mã']).lower(): grid.insert('','end',iid=r['Số'],values=(r['Mã'],r['Loại'],r['Đưa cho'],'Đã khóa' if r['Khóa'].strip() else r['Ngày đưa']),tags=('off',) if r['Khóa'].strip() else ())
    def take(trial):
        try: r=give(name.get(),trial)
        except SystemExit as e: tell(str(e),RED); return
        copy(r); tell(f'{r["Mã"]}   {r["Loại"].lower()}, cho {r["Đưa cho"]}\nĐã chép sẵn tin nhắn. Dán vào khung chat là xong.'); name.delete(0,'end'); refresh()
    button(line,'Mã dùng thử',lambda:take(True)).pack(side='right',padx=(px(8),0)); button(line,'Lấy mã',lambda:take(False),True).pack(side='right'); name.bind('<Return>',lambda e:take(False))
    def beside(work): threading.Thread(target=lambda:news.put(work()),daemon=True).start()      # GitHub may take its time
    def standing(now):
        """now: the version that people get, '' for none, None when GitHub does not answer."""
        for x in deeds.winfo_children(): x.destroy()
        here=updates.packed(); fresh=here and now is not None and (not now or updates.order(here)>updates.order(now))
        told.configure(fg=MUTED,text='Chưa hỏi được GitHub xem mọi người đang có bản nào.' if now is None else f'Mọi người đang nhận VẦN {now}.' if now else 'Chưa phát hành bản nào trên mạng.')
        if fresh: told.configure(fg=WHITE,text=told['text']+f' VẦN {here} đã đóng gói xong.'); button(deeds,f'Phát hành {here}',lambda:publish(here),True).pack(side='right',pady=px(8))
        elif now: button(deeds,'Chép link tải',lambda:(clip(updates.link()),tell('Đã chép link tải. Link này luôn dẫn tới bản mới nhất.'))).pack(side='right',pady=px(8))
        else: button(deeds,'Hỏi lại',lambda:beside(ask)).pack(side='right',pady=px(8))
        strip.pack(fill='x',padx=px(24),pady=(0,px(12)),after=head)
    def ask(): now=updates.online(); return lambda:standing(now)
    def publish(v):
        if not messagebox.askyesno('Phát hành',f'Ai đang dùng VẦN cũng sẽ tự lên bản {v}, và ai có link là tải được. Không rút lại được, chỉ ra bản mới hơn để thay.\n\nPhát hành?',parent=top): return
        for x in deeds.winfo_children(): x.destroy()
        def work():
            try: updates.publish(v,lambda s:news.put(lambda:told.configure(fg=GOLD,text=s+'…'))); return lambda:(standing(v),clip(updates.link()),tell(f'VẦN {v} đã ra mắt. Đã chép sẵn link tải, dán cho ai cũng được.'))
            except (SystemExit,Exception) as e: text=str(e); return lambda:(standing(None),told.configure(fg=RED,text='Chưa phát hành được.'),tell(text,RED))
        beside(work)
    def listen():
        while not news.empty(): news.get()()
        top.after(100,listen)
    def chosen(): s=grid.selection(); return int(s[0])-1 if s else None
    def again(*_):
        if chosen() is not None: r=read()[chosen()]; copy(r); tell(f'{r["Mã"]}\nĐã chép lại tin nhắn cho {r["Đưa cho"]}.')
    def change(act):
        i=chosen()
        if i is None: return
        rows=read(); act(rows[i]); write(rows); refresh()
    def rename():
        if chosen() is None: return
        if not name.get().strip(): tell('Gõ tên mới vào ô “Đưa cho” trước, rồi chọn Sửa tên.',RED); return
        change(lambda r:r.update({'Đưa cho':name.get().strip()})); name.delete(0,'end')
    def back():
        if messagebox.askyesno('Thu hồi mã','Mã trở lại kho và sẽ được đưa cho người khác.\nChỉ làm vậy khi chưa gửi mã đi. Thu hồi?',parent=top): change(lambda r:r.update({'Đưa cho':'','Ngày đưa':''}))
    def block():
        r=read()[chosen()]; on=not r['Khóa'].strip()
        if messagebox.askyesno('Khóa mã' if on else 'Mở khóa','Mã bị khóa thôi dùng được từ bản VẦN phát hành sau. Khóa mã này?' if on else 'Cho mã này dùng lại từ bản sau?',parent=top): change(lambda r:r.update({'Khóa':'x' if on else ''}))
    menu=tk.Menu(top,tearoff=0,bg=TILE,fg=WHITE,activebackground='#3a3220',activeforeground=GOLD,font=face(10),relief='flat')
    for text,act in (('Chép lại tin nhắn',again),('Sửa tên theo ô “Đưa cho”',rename),('Khóa hoặc mở khóa',block),('Thu hồi về kho',back)): menu.add_command(label=text,command=act)
    def right(e):
        row=grid.identify_row(e.y)
        if row: grid.selection_set(row); menu.tk_popup(e.x_root,e.y_root)
    grid.bind('<Double-1>',again); grid.bind('<Button-3>',right); find.bind('<KeyRelease>',refresh); name.focus_set(); refresh(); beside(ask); listen(); top.update()
    try: dark=ctypes.c_int(1); ctypes.windll.dwmapi.DwmSetWindowAttribute(int(top.wm_frame(),16),20,ctypes.byref(dark),4)      # a dark title bar
    except Exception: pass
    return top

def main(a):
    if not a: window().mainloop(); return
    if a[0]=='new': rows=add(read(),int(a[1]),int(a[2]) if len(a)>2 else 0); write(rows); print(write_table(rows),'mã trong danh sách. Build lại để bản mới nhận các mã vừa tạo.')
    elif a[0]=='table': print(write_table(read()),'mã trong van/codes.bin')
    elif a[0]=='give': r=give(a[1] if len(a)>1 else '',len(a)>2); print(message(r))
    elif a[0]=='check':
        bad=check(a[1]); print('\n'.join(bad) if bad else 'Chương trình nhận đủ mã và không lộ mã nào.'); sys.exit(bool(bad))
    elif a[0]=='stats': rows=read(); print(f'{len(rows)} mã, còn {len(free(rows))} dùng mãi và {len(free(rows,True))} dùng thử, đã khóa {sum(bool(r["Khóa"].strip()) for r in rows)}')
    else: sys.exit(__doc__)
if __name__=='__main__': main(sys.argv[1:])
