"""Build van/rhymes.bin, the word bank behind the rhyme panel, and kho-van.txt, the same words to read.

    python -I -X utf8 make.py DATA WORK

DATA holds the public texts named in SOURCES, one folder each. WORK keeps results between runs.
phrases.txt, english.txt and syllables.txt next to this script are written by hand.
"""
import os
os.environ.setdefault('OPENBLAS_NUM_THREADS','8')      # more of them only get in each other's way on a busy computer
import sys,os,re,bz2,gzip,html,json,struct,time,pickle,hashlib,unicodedata as ud
from collections import Counter,defaultdict
from concurrent.futures import ThreadPoolExecutor
from functools import lru_cache
from multiprocessing import Pool
import numpy as np
SOURCES='''subs/vi.txt.gz         OpenSubtitles 2018, https://opus.nlpl.eu/OpenSubtitles-v2018.php
freq/vi_full.txt       https://github.com/hermitdave/FrequencyWords (content/2018/vi)
kaikki/vi.jsonl        the English Wiktionary, CC BY-SA, https://kaikki.org/dictionary/Vietnamese
viwiktionary/vi.xml.bz2 the Vietnamese Wiktionary, CC BY-SA, https://dumps.wikimedia.org/viwiktionary
wikisource/vi.xml.bz2  https://dumps.wikimedia.org/viwikisource
wikiquote/vi.xml.bz2   https://dumps.wikimedia.org/viwikiquote'''
HERE=os.path.dirname(os.path.abspath(__file__))
T0=time.time()
def say(*a): print(f'{time.time()-T0:6.1f}s',*a,flush=True)
nfc=lambda s:ud.normalize('NFC',s)

# ---- Sounds ----------------------------------------------------------------
TONES={'\u0300':1,'\u0301':2,'\u0323':3,'\u0309':4,'\u0303':5}      # huyền sắc nặng hỏi ngã
MARK={v:k for k,v in TONES.items()}
ONSETS=sorted('b c ch d đ g gh gi h k kh l m n ng ngh nh p ph qu r s t th tr v x'.split(),key=len,reverse=True)
RHYMES=set('''a ac ach ai am an ang anh ao ap at au ay ăc ăm ăn ăng ăp ăt âc âm ân âng âp ât âu ây e ec em en eng eo ep et
ê êch êm ên ênh êp êt êu i ia ich iêc iêm iên iêng iêp iêt iêu im in inh ip it iu o oa oac oach oai oam oan oang oanh oao oap oat oay
oăc oăm oăn oăng oăt oc oe oem oen oeo oet oi om on ong oong ooc op ot ô ôc ôi ôm ôn ông ôp ôt ơ ơi ơm ơn ơp ơt u ua uân uâng uât uây uc
uê uêch uênh ui um un ung uơ uôc uôi uôm uôn uông uôt up ut uy uya uych uyên uyêt uynh uyt uyu uyn uyp ư ưa ưc ưi ưn ưng ươc ươi ươm ươn ương
ươp ươt ươu ưt ưu y yêm yên yêng yêt yêu yêc ynh yt ych yn ưm'''.split())
STOPS=('p','t','c','ch')
@lru_cache(None)
def split(word):
    """(onset, rhyme letters, tone), or None when it is not a Vietnamese syllable."""
    tone=0; out=[]
    for ch in ud.normalize('NFD',word.lower()):
        if ch in TONES:
            if tone: return None
            tone=TONES[ch]
        else: out.append(ch)
    s=nfc(''.join(out))
    if not s or len(s)>7: return None
    for o in ONSETS+['']:
        if not s.startswith(o): continue
        r=s[len(o):]
        if o=='gi' and (not r or r[0]=='ê' or r in ('n','m','t','p','ch','nh','ng')): continue      # gì, gìn, giếng
        if o=='qu':
            if r=='ôc': return ('qu','ôc',tone) if tone in (2,3) else None
            if not r or r not in RHYMES or r[0] in 'uưo': return None
        if r in RHYMES:
            if o in ('c','ng','g') and r[0] in 'eêiy' and not (o=='g' and r[0]=='i'): return None
            if o in ('k','gh','ngh') and r[0] not in 'eêiy': return None
            if r.endswith(STOPS) and not r.endswith('nh') and tone not in (2,3): return None
            if r[0]=='y' and o not in ('','qu') and r!='y': return None
            if o=='p' and r not in ('in','a','i','ê','ô','o'): return None
            return (o,r,tone)
    return None
@lru_cache(None)
def standard(word):
    """One spelling for each syllable, with the tone mark in its traditional place: hòa, khỏe, thúy."""
    p=split(word)
    if not p: return None
    o,r,t=p; n=0
    while n<len(r) and r[n] in 'aăâeêioôơuưy': n+=1
    marked=[i for i,ch in enumerate(r[:n]) if ch in 'ăâêôơư']
    at=marked[-1] if marked else 0 if n==1 else (1 if r[n:] else 0) if n==2 else 1
    if r[:2]=='oo': at=1
    return o+r[:at]+(nfc(r[at]+MARK[t]) if t else r[at])+r[at+1:]
GLIDE={'oa':'a','oă':'ă','oe':'e','uy':'i','uê':'ê','uơ':'ơ','uâ':'â'}
@lru_cache(None)
def heard(o,r):
    """(glide, vowel, ending) as they sound. 'qu' carries a glide, but 'quốc' sounds like 'cuốc'."""
    g=o=='qu'
    if g and r=='ôc': return (False,'uô','c')
    if r=='uya': return (True,'iê','')
    if r[:3]=='uyê': return (True,'iê',r[3:])
    if len(r)>1 and r[:2] in GLIDE: g=True; r=GLIDE[r[:2]]+r[2:]
    if r in ('ia','ua','ưa'): return (g,{'ia':'iê','ua':'uô','ưa':'ươ'}[r],'')
    if r[0]=='y': r='i'+r[1:]
    if r in ('oong','ooc'): return (g,'o',r[2:])
    n=2 if r[:2] in ('iê','uô','ươ') else 1
    v,c=r[:n],r[n:]
    if c=='y': v,c={'a':'ă'}.get(v,v),'i'       # "ay" is a short a followed by i
    if v=='a' and c=='u': v='ă'                 # "au" is a short a followed by u
    return (g,v,'u' if c=='o' else c)
def spelled(v,c):
    """How a sound is usually written: the name of a rhyme."""
    if not c: return {'iê':'ia','uô':'ua','ươ':'ưa'}.get(v,v)
    if c=='i': return {'ă':'ay','â':'ây'}.get(v,v+'i')
    if c=='u': return {'ă':'au','a':'ao','e':'eo'}.get(v,v+'u')
    return v+c
NEXT={frozenset(p.split('-')) for p in 'i-ê ê-e i-iê iê-ê ư-ơ ơ-â ư-ươ ươ-ơ a-ă ă-â u-ô ô-o u-uô uô-ô'.split()}
FAR={frozenset(p.split('-')) for p in 'a-ơ a-â ơ-ô iê-e uô-o ươ-â ơ-ă'.split()}
ENDS={frozenset(p.split('-')) for p in 'n-ng t-c n-nh t-ch'.split()}
KIND={**{c:1 for c in ('m','n','ng','nh')},**{c:2 for c in ('p','t','c','ch')}}
def near(a,b):
    """0 no rhyme, 1 loose, 2 near, 3 very near, 4 the same."""
    if a==b: return 4
    (v,c),(w,d)=a,b; vowel=2 if v==w else 1 if frozenset((v,w)) in NEXT else 0
    if c==d: return 3 if vowel else 2 if frozenset((v,w)) in FAR else 0
    if v==w and frozenset((c,d)) in ENDS: return 3
    if v==w and KIND.get(c) and KIND.get(c)==KIND.get(d): return 2
    if vowel and frozenset((c,d)) in ENDS: return 1
    return 0

# ---- Texts -----------------------------------------------------------------
TOK=re.compile(r"[^\W\d_]+|\d+|[^\w\s]|\n")
def syllable_table(data):
    c=Counter()
    for line in open(data+'/freq/vi_full.txt',encoding='utf-8'):
        w,n=line.rsplit(' ',1); s=standard(nfc(w))
        if s: c[s]+=int(n)
    for w in own_words(data): c[w]+=1
    for w in hand_phrases():
        for x in w.split(): c[x]+=1
    return [w for w,_ in c.most_common()]
def everyday():
    out=[(x,standard(x)) for l in open(HERE+'/syllables.txt',encoding='utf-8') if l[0]!='#' for x in nfc(l).split()]
    assert all(s for _,s in out),[x for x,s in out if not s]
    return [s for _,s in out]
# Spellings that only point to another word, and names of letters.
ASIDE={'alt-of','form-of','obsolete','misspelling','nonstandard','abbreviation','pronunciation-spelling','letter','romanization','archaic'}
def entries(data):
    """The Vietnamese entries of both Wiktionaries, as they are written there."""
    for l in open(data+'/kaikki/vi.jsonl',encoding='utf-8'):
        j=json.loads(l)
        if ' ' in j['word'] or any(not ASIDE&set(x.get('tags',())) for x in j.get('senses',())) and j.get('pos') not in ('character','letter','romanization','symbol'): yield j['word']
    kept=data+'/viwiktionary/titles.txt'
    if not os.path.exists(kept):
        mine=re.compile(r'\{\{-vie-\}\}|\{\{langname\|vi\}\}|==\s*Tiếng Việt\s*==')
        names=[html.unescape(t) for t,ns,text in wiki(data+'/viwiktionary/vi.xml.bz2') if ns=='0' and (mine.search(text) or ' ' in t and text.lstrip()[:9].lower()=='#redirect')]
        open(kept,'w',encoding='utf-8',newline='\n').write('\n'.join(names))
    yield from open(kept,encoding='utf-8').read().split('\n')
@lru_cache(None)
def headwords(data):
    """The entries that consist of Vietnamese syllables, as lists of them. Names stay out."""
    out={}
    for w in entries(data):
        p=nfc(w).replace('-',' ').split(); s=[standard(x) for x in p]
        if s and all(s) and sum(x[0].isupper() for x in p)<min(2,len(p)): out[tuple(s)]=1
    return list(out)
@lru_cache(None)
def own_words(data):
    """Every syllable that can be suggested: those of Wiktionary and syllables.txt."""
    return dict.fromkeys([x for w in headwords(data) for x in w]+everyday(),1)
def hand_phrases():
    out={}
    for line in open(HERE+'/phrases.txt',encoding='utf-8'):
        if line[0]!='#':
            for w in line.split(':',1)[1].split(','):
                s=[standard(x) for x in nfc(w).split()]; assert all(s),w; out[' '.join(s)]=1
    return out
def tokens(job):
    k,text,work,index=job; ids=[]; cap=[]; cache={}; start=True
    for a in range(0,len(text),20000):                       # normalising one long string would take minutes
        for tok in TOK.findall(nfc(text[a:a+20000])):
            hit=cache.get(tok)
            if hit is None: hit=cache[tok]=(index.get(standard(tok),-1) if tok[0].isalpha() else -1,tok[0].isupper())
            i,big=hit; ids.append(i); cap.append(1 if big and not start else 0)
            start=i<0 and not tok[0].isalnum() and tok not in ',;:'      # a capital only says something inside a sentence
    np.save(f'{work}/ids{k}.npy',np.array(ids,np.int16)); np.save(f'{work}/cap{k}.npy',np.array(cap,np.uint8)); return len(ids)
def wiki(path):
    raw=bz2.open(path).read().decode('utf-8','ignore')
    for m in re.finditer(r'<title>(.*?)</title>.*?<ns>(\d+)</ns>.*?<text[^>]*>(.*?)</text>',raw,re.S): yield m[1],m[2],html.unescape(m[3])
def plain(x):
    x=re.sub(r'<ref.*?</ref>|<ref[^>]*/>','',x,flags=re.S); x=re.sub(r'\{\{[^{}]*\}\}','',x); x=re.sub(r'\[\[(?:[^|\]]*\|)?([^\]]*)\]\]',r'\1',x)
    return html.unescape(re.sub(r"<[^>]+>|'''?|\[https?:[^\]]*\]",'',x))
def verse(data):
    """Lines of poems from Wikisource, proverbs and folk verse from Wikiquote."""
    out={}
    for title,ns,text in wiki(data+'/wikisource/vi.xml.bz2'):
        if ns in ('0','104','106'):
            for b in re.findall(r'<poem[^>]*>(.*?)</poem>',text,re.S): out.update((nfc(l.strip()),1) for l in plain(b).split('\n') if l.strip())
    for title,ns,text in wiki(data+'/wikiquote/vi.xml.bz2'):
        if ns=='0' and re.search('tục ngữ|ca dao|thành ngữ',(title+text[:3000]).lower()):
            out.update((nfc(plain(l).strip('*:# ').strip()),1) for l in text.split('\n') if l.startswith(('*',':','#')))
    return list(out)                                          # several editions repeat the same poem
def dictionary(data):
    return {' '.join(w) for w in headwords(data) if 2<=len(w)<=8}

# ---- Phrases ---------------------------------------------------------------
def ngrams(ids,cap,least,N,chunk):
    """For 2 to 4 syllables: how often, in how many places, at the end of a clause, with capitals, and how it goes on."""
    L=len(ids); pad=np.concatenate([ids,np.full(8,-1,ids.dtype)]); big=np.concatenate([cap,np.zeros(8,np.uint8)])==1
    c1=np.bincount(ids[ids>=0],minlength=N).astype(float); total=c1.sum(); first=np.concatenate([[True],ids[:-1]<0])
    def count(n):
        ok=np.ones(L,bool); code=np.zeros(L,np.int64); caps=np.zeros(L,np.int8)
        for j in range(min(n,4)): x=pad[j:j+L]; ok&=x>=0; code=code*N+np.where(x>=0,x,0); caps+=big[j:j+L]
        if n==5:                                               # the code of five syllables would not fit into 64 bits
            ok&=pad[4:4+L]>=0; at=np.nonzero(ok)[0]; _,rank=np.unique(code[at],return_inverse=True)
            c=rank*N+pad[4:4+L][at]; order=np.argsort(c,kind='stable'); at=at[order]; c=c[order]
        else: at=np.nonzero(ok)[0]; order=np.argsort(code[at],kind='stable'); at=at[order]; c=code[at]
        head=np.nonzero(np.concatenate([[True],c[1:]!=c[:-1]]))[0]; add=lambda v:np.add.reduceat(v.astype(np.int64),head)
        k=np.diff(np.append(head,len(c))); u=code[at[head]]    # and what is left without the last or the first syllable:
        if n==5: return u,k,None,u,code[at[head]+1]
        less=(u//N,u%N**(n-1))
        place=at//chunk; fresh=np.concatenate([[True],(c[1:]!=c[:-1])|(place[1:]!=place[:-1])])
        return u,k,dict(d=add(fresh),e=add(pad[n:n+L][at]<0),s=add(first[at]),q=add(caps[at]>=min(n,2))),*less
    with ThreadPoolExecutor(4) as pool: raw=dict(zip((2,3,4,5),pool.map(count,(2,3,4,5))))
    out={}
    for n in (2,3,4):
        u,k,r,_,_=raw[n]; _,many,_,start,rest=raw[n+1]; right=np.zeros(len(u)); left=np.zeros(len(u))
        np.maximum.at(right,np.searchsorted(u,start),many); np.maximum.at(left,np.searchsorted(u,rest),many)
        p=np.stack([(u//N**(n-1-j))%N for j in range(n)],1); lp=np.log(k/total)
        npmi=(lp-np.log(c1[p]/total).sum(1))/(-lp*(n-1)); keep=k>=least[n]
        out[n]={'p':p[keep],'c':k[keep],'m':npmi[keep],'l':(left/k)[keep],'r':(right/k)[keep],**{x:v[keep] for x,v in r.items()}}
    return out,c1
RUDE='địt đụ lồn cặc buồi đéo cứt ỉa dái đĩ điếm hiếp cu đít ị đái dâm vú kiếp cặk loz đỵt'
RUDE2='mẹ kiếp|con cu|thổi kèn|chó đẻ|khốn nạn|khốn kiếp|bọn khốn|thằng khốn|lũ khốn|tên khốn|đồ khốn|chết tiệt|con điếm|tình dục|dương vật|âm đạo|thủ dâm|khiêu dâm|ấu dâm|cưỡng hiếp|hãm hiếp|tự tử|tự sát|phá thai|mọi đen|bọn mọi|da đen|thằng mọi|quan hệ tình|tinh trùng|bao cao su|bộ ngực|ngực trần|khỏa thân'
KIEP='một kiếp|số kiếp|muôn kiếp|trọn kiếp|vạn kiếp|bao kiếp|kiếp người|kiếp phù du|kiếp sau|kiếp trước|duyên kiếp|đời kiếp'
HEAD='là của thì mà và nhưng rằng các những cái với để vì nếu nên bị được rồi này đó kia ấy thôi à ạ ư nhé nhỉ hả lắm nữa ơi hay hoặc cũng vẫn đều chứ nha đấy sao gì nào đâu luôn quá cả ngài thưa khi do bởi mới mấy tới tuy dù'
TAIL='là của thì mà và nhưng rằng các những một mỗi cái với để vì nếu khi như đã sẽ đang rất hơi bị từ ở tại cho được hay hoặc cũng vẫn đều chứ nên do bởi mới mấy càng vừa sắp tuy dù chưa chẳng ông bà cô chú ngài cậu sếp ạ à hả nhỉ nhé nha vậy đó này kia ấy thế đấy theo có không phải cần muốn'
TALK='tôi ta hắn ngài ông bà cậu sếp họ mày tao nó bọn tớ chúng tụi cháu bác chú anh cô'
def choose(A,B,SYL,D,hand):
    """phrase -> [score, sources]: d dictionary, s subtitles, v verse, h written by hand, r only in the dictionary."""
    ID={w:i for i,w in enumerate(SYL)}; code=lambda t:[ID[x] for x in t.split() if x in ID]
    rude,head,tail,talk=map(code,(RUDE,HEAD,TAIL,TALK)); Q={}
    def put(t,score,src):
        old=Q.get(t)
        if not old: Q[t]=[score,src]
        else: old[0]=max(old[0],score); old[1]+=src if src not in old[1] else ''
    for X,src,limits in ((A,'s',{2:(.2,.62,.06,6,5),3:(.27,.5,.14,8,7),4:(.33,.45,.2,8,8)}),(B,'v',{2:(.3,.75,.2,3,2),3:(.34,.7,.4,3,2),4:(.4,.7,.5,3,2)})):
        for n in (2,3,4):
            a=X[n]; least,go,ends,seen,places=limits[n]; p=a['p']; er=a['e']/a['c']
            bad=np.isin(p,rude).any(1); name=a['q']>a['c']*.33; chat=np.isin(p,talk).sum(1)*(src=='s')
            good=(a['m']>=least)&(a['l']<=go)&(a['r']<=go)&(er>=ends)&(a['c']>=seen)&(a['d']>=places)&~np.isin(p[:,0],head)&~np.isin(p[:,-1],tail)&~bad&~name&(chat<=(n>2))
            spread=np.minimum(a['c'],3*a['d']); end=np.minimum(a['e'],2*a['d'])      # one film repeating a line does not make it common
            score=np.log2(1+end)+.35*np.log2(1+spread) if src=='s' else .9*np.log2(1+end)+.5*np.log2(1+spread)
            bonus=3*(a['m']-least)-1.2*chat
            for i in range(len(p)):
                t=tuple(p[i].tolist())
                if ' '.join(SYL[x] for x in t) in D:
                    if not bad[i] and not (name[i] and (src=='v' or a['c'][i]<400)): put(t,score[i]+2.5,src+'d')
                elif good[i]: put(t,score[i]+bonus[i],src)
    for w in D:
        t=tuple(ID.get(x,-1) for x in w.split())
        if min(t)>=0 and t not in Q and not set(t)&set(rude): put(t,.5,'r')
    for w in hand: put(tuple(ID[x] for x in w.split()),0,'h')
    worse=[tuple(ID.get(y,-1) for y in x.split()) for x in RUDE2.split('|')]; fine={tuple(ID.get(y,-1) for y in x.split()) for x in KIEP.split('|')}
    for t in list(Q):
        if t not in fine and 'h' not in Q[t][1] and any(t[i:i+len(w)]==w for w in worse for i in range(len(t))): del Q[t]
    return Q

# ---- Meaning ---------------------------------------------------------------
def segment(job):
    """Longest match over the chosen phrases. Everything else stays a single syllable."""
    k,work,index=job; a=np.load(f'{work}/ids{k}.npy').tolist(); out=[]; i=0; n=len(a); get=index.get
    while i<n:
        x=a[i]
        if x<0: i+=1; continue
        w=None
        if i+1<n and (y:=a[i+1])>=0:
            if i+2<n and (z:=a[i+2])>=0:
                if i+3<n and (v:=a[i+3])>=0 and (w:=get((x,y,z,v))) is not None: out.append(w); i+=4; continue
                if (w:=get((x,y,z))) is not None: out.append(w); i+=3; continue
            if (w:=get((x,y))) is not None: out.append(w); i+=2; continue
        out.append(x); i+=1
    np.save(f'{work}/seg{k}.npy',np.array(out,np.int32)); return len(out)
def vectors(W,names,dim,least=8,C=7000):
    """Words that keep the same company get similar vectors: smoothed PPMI, then a randomised SVD."""
    cnt=np.bincount(W,minlength=names); order=np.argsort(-cnt,kind='stable'); keep=order[cnt[order]>=least]; V=len(keep); rank=np.full(names,-1,np.int32); rank[keep]=np.arange(V)
    X=rank[W]; f=cnt[keep]/len(W); rng=np.random.default_rng(1); X=X[X>=0]; X=X[rng.random(len(X))<np.sqrt(np.minimum(1,2e-4/f[X]))]
    M=np.zeros(V*C,np.float32)
    def pairs(d):
        a,b=X[:-d].astype(np.int64),X[d:].astype(np.int64); out=[]
        for p,q in ((a,b),(b,a)): ok=q<C; out.append(np.unique(p[ok]*C+q[ok],return_counts=True))
        return d,out
    with ThreadPoolExecutor(4) as pool:
        for d,got in pool.map(pairs,range(1,7)):
            for u,n in got: M[u]+=n*(7-d)/6
    M=M.reshape(V,C); c=M.sum(0)**.75; c/=c.sum()
    with np.errstate(divide='ignore'): M=np.maximum(np.log(np.maximum(M,1e-9)/(M.sum(1,keepdims=True)*c)).astype(np.float32)-.2,0)
    Y=M@rng.standard_normal((C,dim+30)).astype(np.float32)
    for _ in range(4): Y,_=np.linalg.qr(Y); Z,_=np.linalg.qr(M.T@Y); Y=M@Z
    q,_=np.linalg.qr(Y); u,s,_=np.linalg.svd(q.T@M,full_matrices=False); E=(q@u[:,:dim])*np.sqrt(s[:dim]); E-=E.mean(0)
    return (E/(np.linalg.norm(E,axis=1,keepdims=True)+1e-9)).astype(np.float32),rank,cnt
unit=lambda X:X/(np.linalg.norm(X,axis=1,keepdims=True)+1e-9)
def codebooks(X,m,it=16,seed=0):
    """Residual quantisation: every vector becomes a sum of m entries, one from each book."""
    rng=np.random.default_rng(seed); S=X[rng.permutation(len(X))[:60000]]; books=[]; R=X.copy(); Q=S.copy()
    def nearest(R,C): return np.concatenate([((C*C).sum(1)-2*R[i:i+20000]@C.T).argmin(1) for i in range(0,len(R),20000)])
    codes=[]
    for _ in range(m):
        C=Q[rng.choice(len(Q),256,replace=False)].copy()
        for _ in range(it):
            a=nearest(Q,C); n=np.bincount(a,minlength=256); s=np.zeros_like(C); np.add.at(s,a,Q); ok=n>0
            C[ok]=s[ok]/n[ok,None]; C[~ok]=Q[rng.choice(len(Q),int((~ok).sum()))]
        Q-=C[nearest(Q,C)]; a=nearest(R,C); R-=C[a]; books.append(C); codes.append(a)
    return np.stack(books),np.stack(codes,1).astype(np.uint8),X-R
def logistic(X,y,w,steps=300,rate=2.,decay=1e-3):
    X=np.c_[X,np.ones(len(X))]; b=np.zeros(X.shape[1]); w=w/w.sum()
    for _ in range(steps): p=1/(1+np.exp(-X@b)); b-=rate*(X.T@(w*(p-y))+decay*b)
    return b

CARRIER='''// The word bank behind the rhyme panel, made by rhymes/make.py. SHA-256 of rhymes.bin:
// %s
#include <stddef.h>
#include <string.h>
#pragma clang diagnostic ignored "-Wc23-extensions"
static const unsigned char bank[]={
#embed "rhymes.bin"
};
size_t win_bank(unsigned char *p,size_t n){
    if(n>=sizeof(bank))memcpy(p,bank,sizeof(bank));
    return sizeof(bank);
}
'''
# The bank derives from works under CC BY-SA, so it is under CC BY-SA too, and everybody may have it as text.
ABOUT='''Kho vần của VẦN, sổ viết lời. Giấy phép: CC BY-SA 4.0, https://creativecommons.org/licenses/by-sa/4.0/deed.vi
Ai cũng được dùng lại, sửa và chia sẻ, miễn là ghi nguồn và giữ nguyên giấy phép này.

Làm ra từ các nguồn dưới đây, đã lọc, chấm điểm và thêm phần tự viết:
- Wiktionary tiếng Việt, https://vi.wiktionary.org, CC BY-SA 4.0
- Wiktionary tiếng Anh, phần tiếng Việt, qua https://kaikki.org/dictionary/Vietnamese, CC BY-SA 4.0
- FrequencyWords của Hermit Dave, https://github.com/hermitdave/FrequencyWords, CC BY-SA 4.0
- Wikisource và Wikiquote tiếng Việt, https://vi.wikisource.org, https://vi.wikiquote.org, CC BY-SA 4.0
- OpenSubtitles 2018, http://www.opensubtitles.org, qua OPUS: P. Lison và J. Tiedemann, 2016, OpenSubtitles2016:
  Extracting Large Parallel Corpora from Movie and TV Subtitles. Chỉ dùng để đếm xem từ nào hay gặp và hay đi cùng nhau.
'''
def readable(path,words,phrases):
    with open(path,'w',encoding='utf-8',newline='\n') as f:
        f.write(ABOUT+f'\n== {len(words)} tiếng ==\n'+' '.join(words)+'\n')
        for n in (2,3,4,5):
            mine=sorted(p for p in phrases if p.count(' ')+1==n or n==5 and p.count(' ')>3); f.write(f'\n== {len(mine)} cụm {n if n<5 else "từ 5"} tiếng ==\n'+'\n'.join(mine)+'\n')
# ---- Choosing --------------------------------------------------------------
def meanings(items,names,E,rank,cnt,total):
    """A vector for every phrase: its own when it is common, otherwise a blend with the words it is made of."""
    at={t:rank[i] for i,t in enumerate(names) if rank[i]>=0}; c={t:cnt[i] for i,t in enumerate(names) if rank[i]>=0}; X=np.zeros((len(items),E.shape[1]),np.float32)
    idf=lambda t:max(.3,np.log2(total/c[t])-6.5)
    for k,t in enumerate(items):
        own=at.get(t); v=np.zeros(E.shape[1],np.float32); i=0
        while i<len(t):
            for n in range(min(4,len(t)-i),0,-1):
                p=t[i:i+n]
                if p in at and p!=t: v+=E[at[p]]*idf(p); break
            i+=n
        m=np.linalg.norm(v); v=v/m if m else v
        X[k]=v if own is None else E[own] if not m else (E[own]*c[t]+v*25)/(c[t]+25)
    return unit(X)
def rate(items,Q,X,base,common):
    """How well a phrase does in a lyric: how common it is, plus how much it resembles verse and the hand-written phrases."""
    src=[Q[t][1] for t in items]; s=np.array([Q[t][0] for t in items]); n=np.array([len(t) for t in items])
    hand=np.array(['h' in x for x in src]); poem=np.array(['v' in x for x in src])&~hand; talk=np.array([x!='r' for x in src])&~poem&~hand
    w=hand/max(1,hand.sum())+.35*poem/max(1,poem.sum())+1.35*talk/max(1,talk.sum()); use=w>0
    b=logistic(X[use],(hand|poem)[use].astype(float),w[use]); g=np.clip(np.c_[X,np.ones(len(X))]@b,-5,5)
    rare=np.array([x=='r' for x in src]); q=s*.8+g*1.6+hand*np.where(n==2,4,np.where(n==3,6,8))-rare*3-2*np.array([common[t[-1]] for t in items])
    best=defaultdict(float); key=[tuple(base[x] for x in t) for t in items]
    for k,x in zip(key,s): best[k]=max(best[k],x)
    typo=np.array([best[k]-x>7 and x<6 for k,x in zip(key,s)])             # the same phrase with one other tone is far more common
    weak=rare&(g<.2)|(q<np.where(n==2,-1,np.where(n<5,2.,-9)))
    return q,hand|~(typo|weak),b
def pack(path,data,SYL,Q,names,E,rank,cnt,total,c1,b1):
    P=[split(w) for w in SYL]; base=[(o,r) for o,r,t in P]; N=len(SYL); items=[t for t in Q if len(t)<=8]
    X=meanings(items,names,E,rank,cnt,total); weigh=lambda c:int(np.clip((np.log2(total/max(1,c))-6.5)*24,0,255))
    common=[1-min(1,weigh(cnt[i])/60) for i in range(N)]                      # 0 for a word that says something, 1 for "là", "mà", "ra"
    q,keep,b=rate(items,Q,X,base,common); say('phrases kept',keep.sum(),'of',len(items))
    solo=np.where((rank[:N]>=0)[:,None],E[np.maximum(rank[:N],0)],0); mood=np.clip(np.c_[solo,np.ones(N)]@b,-3,3)*(rank[:N]>=0)
    # Sounds: every rhyme that can be written gets a number.
    sounds=sorted({heard(o,r)[1:] for r in RHYMES for o in ('','qu')},key=lambda k:spelled(*k)); at={k:i for i,k in enumerate(sounds)}
    letters=sorted((r.encode(),at[heard('',r)[1:]],heard('',r)[0]) for r in RHYMES)
    # Single words.
    own=own_words(data); ends=Counter(t[-1] for t,k in zip(items,keep) if k); hands=Counter(t[-1] for t in items if 'h' in Q[t][1])
    picked=set(everyday()); shown=np.array([w in own for w in SYL]); ew=np.array([ends[i] for i in range(N)]); hw=np.array([hands[i] for i in range(N)])
    sq=np.log2(1+c1)+.7*np.log2(1+b1)+1.6*np.log2(1+hw)+.8*np.log2(1+ew)+mood*1.2; rare=(c1<12)&(b1<4)&(hw==0)&(ew<3)&~np.array([w in picked for w in SYL])
    # Only syllables that something needs, in the order of their spelling, so that the app can look them up.
    used=set(np.nonzero(shown)[0].tolist())|{x for t,k in zip(items,keep) if k for x in t}; order=sorted(used,key=lambda i:SYL[i].encode()); new={i:k for k,i in enumerate(order)}
    say('syllables',len(order),'shown',int(shown.sum()),'rare',int((rare&shown).sum()),'| rhymes',len(sounds))
    info=np.array([heard(*base[i]) + (P[i][2],) for i in order],dtype=object)
    lo,hi=np.percentile(sq[shown],[0,100]); level=lambda v,lo,hi:np.clip(np.round((v-lo)/(hi-lo)*255),0,255).astype(np.uint8)
    # Meaning codes.
    chosen=[i for i in range(len(items)) if keep[i]]; dim=48; take=lambda M:unit(M[:,:dim]); XX=np.concatenate([take(solo[order]),take(X[chosen])]).astype(np.float32); known=np.abs(XX).sum(1)>.01
    books,codes,back=codebooks(XX[known],12); full=np.zeros((len(XX),12),np.uint8); full[known]=codes; size=np.zeros(len(XX)); size[known]=np.linalg.norm(back,axis=1)
    scale=127/np.abs(books).max(); books8=np.round(books*scale).astype(np.int8); say('codebooks, error',round(float(((XX[known]-back)**2).sum(1).mean()),3))
    fix=np.clip(np.round(size*200),0,255).astype(np.uint8)                   # length of the packed vector, to compare angles
    blob=[]; index=[]
    def add(name,data): index.append((name,sum(map(len,blob)),len(data))); blob.append(data+b'\0'*(-len(data)%4))
    def texts(name,list_):
        raw=[x.encode() for x in list_]; add(name+' at',np.cumsum([0]+[len(x) for x in raw]).astype('<u4').tobytes()); add(name,b''.join(raw))
    S=len(order); add('counts',struct.pack('<8I',S,len(sounds),len(letters),dim,12,round(float(scale)*1000),0,0))
    texts('syllables',[SYL[i] for i in order])
    add('sound',bytes(at[(v,c)] for g,v,c,t in info)); add('tone',bytes(t|(8 if g else 0)|(16 if shown[i] else 0)|(32 if rare[i] else 0) for (g,v,c,t),i in zip(info,order)))
    add('weight',bytes(weigh(cnt[i]) if rank[i]>=0 else 0 for i in order)); add('syllable codes',full[:S].tobytes()); add('syllable size',fix[:S].tobytes())
    list_=sorted((k for k,i in enumerate(order) if shown[i]),key=lambda k:(at[tuple(info[k][1:3])],-sq[order[k]])); add('words',np.array(list_,'<u2').tobytes())
    add('words at',np.searchsorted([at[tuple(info[k][1:3])] for k in list_],np.arange(len(sounds)+1)).astype('<u4').tobytes()); add('word level',level(sq[order],lo,hi).tobytes())
    texts('rhymes',[spelled(*k) for k in sounds]); add('near',bytes(near(a,b) for a in sounds for b in sounds))
    texts('letters',[l.decode() for l,_,_ in letters]); add('letter sound',bytes(s for _,s,_ in letters)); add('letter glide',bytes(int(g) for _,_,g in letters))
    english=[]
    for line in open(HERE+'/english.txt',encoding='utf-8'):
        if line[0]!='#':
            for e in line.strip().split(';'):
                w,r=(nfc(x.strip()) for x in e.split('=')); p=[]
                for x in r.split():
                    x='b'+x[1:] if x[0]=='p' and x[:2]!='ph' else 'gh'+x[1:] if x[0]=='g' and x[1] in 'eêếéẹệèềẻể' else x; o,l,t=split(x); g,v,c=heard(o,l); p+=[at[(v,c)],t|(8 if g else 0)]
                english.append((p[-2],w,r,p))
    english.sort(); texts('english',[w for _,w,_,_ in english]); texts('reading',[r for _,_,r,_ in english]); add('reading sound at',np.cumsum([0]+[len(p) for *_,p in english]).astype('<u4').tobytes()); add('reading sound',bytes(x for *_,p in english for x in p))
    for n in (2,3,4,8):
        mine=[(j,i) for j,i in enumerate(chosen) if (len(items[i])==n if n<8 else len(items[i])>4)]; end=lambda i:at[heard(*base[items[i][-1]])[1:]]
        mine.sort(key=lambda x:(end(x[1]),-q[x[1]])); ids=[[0xffff]*(n-len(items[i]))+[new[x] for x in items[i]] for _,i in mine]; lo,hi=np.percentile(q[chosen],[.5,99.8])
        add(f'phrases{n}',np.array(ids,'<u2').tobytes()); add(f'phrases{n} at',np.searchsorted([end(i) for _,i in mine],np.arange(len(sounds)+1)).astype('<u4').tobytes())
        add(f'phrases{n} level',level(q[[i for _,i in mine]],lo,hi).tobytes()); add(f'phrases{n} codes',full[[S+j for j,_ in mine]].tobytes()); add(f'phrases{n} size',fix[[S+j for j,_ in mine]].tobytes())
        cn={t:cnt[k] for k,t in enumerate(names) if rank[k]>=0} if n==2 else cn; add(f'phrases{n} weight',bytes(weigh(cn[items[i]]) if items[i] in cn else 90 for _,i in mine)); say(n,'syllables:',len(mine))
    add('books',books8.tobytes()); head=struct.pack('<2I',0x36524e56,len(index)); start=len(head)+8*len(index)
    data=head+b''.join(struct.pack('<2I',start+a,n) for _,a,n in index)+b''.join(blob); open(path,'wb').write(data)
    # The build only notices a new bank when the C file that embeds it changes too.
    open(os.path.dirname(path)+'/rhymes.c','w',encoding='utf-8',newline='\n').write(CARRIER%hashlib.sha256(data).hexdigest())
    readable(HERE+'/kho-van.txt',[SYL[i] for i in order if shown[i]],[' '.join(SYL[x] for x in items[i]) for i in chosen])
    say('written',path,len(data)); return index

def main(data,work):
    import ctypes; ctypes.windll.kernel32.SetPriorityClass(ctypes.c_void_p(-1),0x4000)      # the computer stays free for other work
    out=HERE+'/../van/rhymes.bin'; os.makedirs(work,exist_ok=True); hand=hand_phrases()
    if not os.path.exists(work+'/stage1.pkl'):
        SYL=syllable_table(data); ID={w:i for i,w in enumerate(SYL)}; N=len(SYL); D=dictionary(data); say('syllables',N,'dictionary',len(D),'by hand',len(hand))
        raw=gzip.open(data+'/subs/vi.txt.gz').read().decode('utf-8','ignore'); cut=[0]+[raw.index('\n',len(raw)*i//10)+1 for i in range(1,10)]+[len(raw)]
        lines=verse(data); jobs=[(k,raw[cut[k]:cut[k+1]],work,ID) for k in range(10)]+[(10,'\n'.join(lines),work,ID)]
        with Pool(11) as pool: say('tokens',sum(pool.map(tokens,jobs,1)))
        ids=np.concatenate([np.load(f'{work}/ids{k}.npy') for k in range(10)]).astype(np.int32); cap=np.concatenate([np.load(f'{work}/cap{k}.npy') for k in range(10)])
        A,c1=ngrams(ids,cap,{2:4,3:4,4:4},N,10000); B,b1=ngrams(np.load(work+'/ids10.npy').astype(np.int32),np.load(work+'/cap10.npy'),{2:1,3:1,4:1},N,150)
        Q=choose(A,B,SYL,D,hand); say('phrases',len(Q)); pickle.dump((SYL,A,B,c1,b1,Q),open(work+'/stage1.pkl','wb'))
    SYL,A,B,c1,b1,Q=pickle.load(open(work+'/stage1.pkl','rb')); ID={w:i for i,w in enumerate(SYL)}
    if not os.path.exists(work+'/stage2.npz'):
        names=[(i,) for i in range(len(SYL))]+[t for t in Q if len(t)<5 and Q[t][1]!='r']; index={t:i for i,t in enumerate(names) if len(t)>1}
        with Pool(11) as pool: pool.map(segment,[(k,work,index) for k in range(11)],1)
        W=np.concatenate([np.load(f'{work}/seg{k}.npy') for k in list(range(10))+[10,10]]); E,rank,cnt=vectors(W,len(names),160); say('vectors',E.shape)
        np.savez(work+'/stage2.npz',E=E,rank=rank,cnt=cnt,total=len(W)); pickle.dump(names,open(work+'/names.pkl','wb'))
    names=pickle.load(open(work+'/names.pkl','rb')); z=np.load(work+'/stage2.npz')
    for w in hand:                                            # phrases.txt may have grown since the first step
        old=Q.setdefault(tuple(ID[x] for x in w.split()),[0,'']); old[1]+='' if 'h' in old[1] else 'h'
    pack(out,data,SYL,Q,names,z['E'],z['rank'],z['cnt'],int(z['total']),c1,b1)
if __name__=='__main__': main(*sys.argv[1:3])
