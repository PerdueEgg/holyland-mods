"""The game's sign pictures (msg/mNNNN.tm2) as PNGs, for make_signs.py.

    python3 tm2_to_png.py <US disc's dat/msg> <Japanese disc's dat/msg> OUT_DIR

writes OUT_DIR/us/mNNNN.png and OUT_DIR/jp/mNNNN.png (and copies the US .tm2 files to OUT_DIR/tm2/, whose
headers make_signs.py keeps). Needs Pillow.
"""
import shutil
import struct,sys,os
from PIL import Image
def conv(path,out):
    d=open(path,'rb').read()
    psize=struct.unpack_from('<I',d,4)[0]
    tex0=struct.unpack_from('<Q',d,0x10)[0]
    psm=(tex0>>20)&0x3f; w=1<<((tex0>>26)&15); h=1<<((tex0>>30)&15)
    px=d[0x20:0x20+psize]; clut=d[0x20+psize:]
    if psm==0x14:  # PSMT4
        n=16; idx=[]
        for b in px: idx+= [b&15, b>>4]
    elif psm==0x13:
        n=256; idx=list(px)
    else: raise Exception(hex(psm))
    cols=[struct.unpack_from('4B',clut,i*4) for i in range(n)]
    if n==256:
        sw=cols[:]
        for i in range(256):
            j=i
            if (i&0x18)==0x08: j=i+8
            elif (i&0x18)==0x10: j=i-8
            sw[i]=cols[j]
        cols=sw
    rgba=[ (r,g,b,min(255,a*2)) for r,g,b,a in cols]
    im=Image.new('RGBA',(w,h)); im.putdata([rgba[i] for i in idx[:w*h]])
    im.save(out); return w,h,psm


if __name__ == '__main__':
    us_msg, jp_msg, out = sys.argv[1:4]
    for disc, folder in (('us', us_msg), ('jp', jp_msg)):
        os.makedirs(os.path.join(out, disc), exist_ok=True)
        for f in sorted(os.listdir(folder)):
            if f.lower().endswith('.tm2'):
                conv(os.path.join(folder, f), os.path.join(out, disc, f[:-4] + '.png'))
    os.makedirs(os.path.join(out, 'tm2'), exist_ok=True)
    for f in sorted(os.listdir(us_msg)):
        if f.lower().endswith('.tm2'):
            shutil.copy(os.path.join(us_msg, f), os.path.join(out, 'tm2', f))
    print('done')
