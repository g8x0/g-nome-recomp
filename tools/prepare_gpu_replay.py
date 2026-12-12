"""Convert the opt-in RW2 frame capture to the native GPU replay's binary input."""
from pathlib import Path
import json, math, struct, sys
from PIL import Image

capture=Path(sys.argv[1]); rows=[json.loads(line) for line in capture.read_text().splitlines()]
camera=next(r for r in rows if r['kind']=='camera')['words']
w=camera[0x5C//4]-camera[0x54//4];h=camera[0x60//4]-camera[0x58//4]
palette=next(r for r in rows if r['kind']=='palette')['colors']
textures={r['address']:r for r in rows if r['kind']=='texture' and r['rasterWords']}
polygons=[r for r in rows if r['kind']=='polygon']
shade=Path(str(capture)+'.texture-light.bin').read_bytes()
solid=Path(str(capture)+'.solid-light.bin').read_bytes()
variants={}
for p in polygons:
    m=p['materialWords'];t=m[7];level=max(0,min(31,p['words'][1]>>16)) if m[6]&1 else -1
    if t in textures:variants.setdefault((t,level),len(variants)+1)
def signed(v):return v if v<0x80000000 else v-0x100000000
def flt(v):return struct.unpack('<f',struct.pack('<I',v))[0]
output=capture.with_suffix('.gpu')
with output.open('wb') as f:
    def ints(*values):f.write(struct.pack('<'+'I'*len(values),*values))
    ints(0x33575247,w,h,len(variants),len(polygons));ints(*palette)
    under=Path(str(capture)+'.under.bin').read_bytes();assert len(under)==w*h
    f.write(under)
    for (address,level),identifier in variants.items():
        t=textures[address]
        r=t['rasterWords'].copy();pixels=Path(str(capture)+f'.texture-{address:08X}.bin').read_bytes()
        frames=t['words'][2];selected=t['words'][3]
        if 0<frames<=256 and r[2]%frames==0:
            r[2]//=frames;size=r[2]*r[4];pixels=pixels[selected*size:(selected+1)*size]
        ints(identifier,r[1],r[2],r[4],r[3],len(pixels));ints(*(palette[shade[level*256+i]] if level>=0 else palette[i] for i in range(256)));f.write(pixels)
    for p in polygons:
        m=p['materialWords'];mode=m[6];level=max(0,min(31,p['words'][1]>>16)) if mode&1 else -1
        tex=variants.get((m[7],level),0)
        ints(tex,mode,p['function'],len(p['vertices']))
        for v in p['vertices']:
            x=signed(v[6])/65536;y=signed(v[7])/65536;z=flt(v[5]);rhw=1/z if math.isfinite(z) and z>0.00001 else 1
            color=0xFFFFFFFF if tex else 0xFF000000|palette[solid[(m[2]&0xFFE0)+max(0,level)]]
            raster=textures[m[7]]['rasterWords'] if tex else None
            u=signed(v[19])/(512*raster[1]) if raster else 0
            frame_count=textures[m[7]]['words'][2] if tex else 1
            frame_height=raster[2]//frame_count if raster and 0<frame_count<=256 and raster[2]%frame_count==0 else raster[2] if raster else 1
            t=signed(v[20])/(512*frame_height) if raster else 0
            depth=max(0,min(1,1-0.1*rhw))
            f.write(struct.pack('<4f2I2f',x,y,depth,rhw,color,0,u,t))
for suffix in ['under','baseline']:
    data=Path(str(capture)+'.'+suffix+'.bin').read_bytes();assert len(data)==w*h
    rgb=bytes(channel for index in data for channel in ((palette[index]>>16)&255,(palette[index]>>8)&255,palette[index]&255))
    Image.frombytes('RGB',(w,h),rgb).save(capture.with_name(suffix+'.png'))
print(output, w,h,len(textures),'textures',len(polygons),'polygons')
