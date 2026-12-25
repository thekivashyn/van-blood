"""Draws the app icon in every size Windows asks for: python art/icon.py  writes van/van.ico.
Slanted sound bars on a dark tile, averaged from 256 samples a pixel. The sizes of title bars get
fewer, straight bars on whole pixels, because slanted ones blur there."""
import io,struct
from pathlib import Path
import numpy as np
from PIL import Image
DARK,GOLD=np.array([0x16,0x16,0x19]),np.array([0xff,0xd1,0x2d])
TALL,PLAIN=np.array([9,16,24,13,21,8]),[4,10,6,12,6]
def draw(size,k=16):
    n=size*k; at=(np.arange(n)+.5)*32/n; x,y=np.meshgrid(at,at)
    dx,dy=6-np.minimum(x,32-x),6-np.minimum(y,32-y); tile=~((dx>0)&(dy>0)&(dx*dx+dy*dy>36))
    t=x-4+(y-16)/5; slot=np.clip(t//4,0,5).astype(int); bar=tile&(t>=0)&(t<24)&(t%4<3)&(np.abs(y-16)*2<=TALL[slot])
    mean=lambda a:a.reshape(size,k,size,k).mean((1,3)); tile,bar=mean(tile),mean(bar)
    if size<=24:
        wide=size//8; pitch=wide+1; left=(size-5*pitch+1)//2; bar=np.zeros((size,size))
        for i,h in enumerate(PLAIN):
            for row in range(size):
                if abs(2*row+1-size)<=h*size//16: bar[row,left+i*pitch:left+i*pitch+wide]=tile[row,left+i*pitch:left+i*pitch+wide]
    share=np.divide(bar,tile,out=np.zeros_like(bar),where=tile>0)[...,None]
    return Image.fromarray(np.dstack([DARK+(GOLD-DARK)*share,tile*255]).round().astype(np.uint8),'RGBA')
def entry(size):
    img=draw(size); out=io.BytesIO()
    if size>=128: img.save(out,'PNG',optimize=True); return out.getvalue()
    return struct.pack('<IiiHHIIiiII',40,size,size*2,1,32,0,0,0,0,0,0)+img.transpose(Image.FLIP_TOP_BOTTOM).tobytes('raw','BGRA')+bytes((size+31)//32*4*size)
if __name__=='__main__':
    sizes=[16,20,24,28,32,40,48,64,96,128,256]; parts=[entry(s) for s in sizes]; at=6+16*len(sizes); head=struct.pack('<HHH',0,1,len(sizes))
    for s,p in zip(sizes,parts): head+=struct.pack('<BBBBHHII',s%256,s%256,0,0,1,32,len(p),at); at+=len(p)
    out=Path(__file__).resolve().parent.parent/'van/van.ico'; out.write_bytes(head+b''.join(parts)); print(out,out.stat().st_size,'bytes')
