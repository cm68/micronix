#!/usr/bin/env python3
# draw_wiring.py - V1.1a proto wiring, split by function.
#
# Base: the S-100 FPGA Board V1.1 parts layout print (vendor PDF,
# rendered at 300 dpi).  Coordinates:
#   u = 508 + 10.21*(y_mm - 32.83)
#   v = 447 + 10.21*(274.51 - x_mm)
#
# Every proto part pin is snapped to a hole circle in the layout (BFS
# on the black blob), so every red wire terminates on a pad.  Four
# functional sheets carry only their own nets; a fifth sheet is the
# pin-map table.
#
# Usage: python3 draw_wiring.py /tmp/v11layout/layout.png

import sys, os
from collections import deque
from PIL import Image, ImageDraw, ImageFont

base = sys.argv[1] if len(sys.argv) > 1 else '/tmp/v11layout/layout.png'
here = os.path.dirname(os.path.abspath(__file__))

S, X0, Y0, KX1, KY0 = 10.21, 508.0, 447.0, 274.51, 32.83
def P(x, y): return (X0 + S*(y - KY0), Y0 + S*(KX1 - x))

RED, DARK, BLUE, BLACK, GREY = (210,0,0),(120,0,0),(0,60,170),(20,20,20),(120,120,120)
def font(n, b=False):
    try: return ImageFont.truetype('DejaVuSans-Bold.ttf' if b else 'DejaVuSans.ttf', n)
    except Exception: return ImageFont.load_default()
F, FS, FT, FB = font(26), font(20), font(17), font(32, True)

src0 = Image.open(base).convert('RGB')
W, H = src0.size

# ---------------------------------------------------------------
# pin coordinates
# ---------------------------------------------------------------
def P15(n): return (169.266, 124.816 + (n-1)*2.54)
def P16(n): return (168.427, 69.299 + (n-1)*2.54)
def P19(n): return (164.998, 124.816 + (n-1)*2.54)
def P12(n): return (160.934, 69.23 + (n-1)*2.54)
def P11(n): return (49.474 + ((n-1)//2)*2.54, 40.274 if n & 1 else 37.734)
def P5(n):  return (44.524 + ((n-1)//2)*2.0, 108.811 if n & 1 else 106.811)
def P6(n):  return (33.513 + ((n-1)//2)*2.0, 48.804 if n & 1 else 46.804)
def P33(n): return (177.762 + ((n-1)//2)*2.54, 40.119 if n & 1 else 37.579)

PIN = {}
def add(ref, n, xy): PIN[(ref, str(n))] = xy
for n in range(1,9): add('P15',n,P15(n)); add('P16',n,P16(n))
for n in range(1,9): add('P19',n,P19(n)); add('P12',n,P12(n))
for n in range(1,13): add('P11',n,P11(n))
for n in range(1,33): add('P5',n,P5(n)); add('P6',n,P6(n))
for n in range(1,41): add('P33',n,P33(n))
add('U11',3,(102.164,78.410)); add('U17',9,(117.805,145.263))
add('U17',11,(120.345,137.643)); add('JP2',1,(138.257,153.845))
add('P21',2,(140.843,37.465)); add('P21',4,(145.923,37.465))
add('PB','R1a',(107.638,151.006)); add('PB','R1b',(100.018,151.006))
add('P7',18,(35.56,70.81))
# SW3 2x8 DIP at 210,45 (0.3in rows); pin i top, 17-i bottom
for i in range(8):
    add('SW3', i+1, (178.0+2.54*i, 52.0))
    add('SW3', 16-i, (178.0+2.54*i, 59.62))
# BUF0 74LS245 DIP-20 at 240,80 (0.3in rows)
# U4 rotated: the 10-pin row along X (the good grid), the two rows
# 7.62 mm apart along Y (bend the pins)
for n in range(1,11): add('BUF0', n, (178.0+(n-1)*2.54, 67.0))
for n in range(11,21): add('BUF0', n, (178.0+(20-n)*2.54, 74.62))
# RPDIP 10k x8 SIP-9 at 210,60; R2 at 255,80
for i in range(9): add('RPDIP', i+1, (178.0+2.54*i, 45.0))
add('ROE',1,(222.0,69.0)); add('ROE',2,(224.54,69.0))

def nearest_hole(u, v, r=15):
    u0, v0 = int(round(u)), int(round(v)); best=None
    for dv in range(-r,r+1):
        for du in range(-r,r+1):
            x,y=u0+du,v0+dv
            if 0<=x<W and 0<=y<H and src0.getpixel((x,y))[0] < 110:
                dd=du*du+dv*dv
                if best is None or dd<best[0]: best=(dd,x,y)
    if best is None: return None
    sx,sy=best[1],best[2]; seen={(sx,sy)}; q=deque([(sx,sy)]); n=0; su=sv=0
    while q:
        x,y=q.popleft(); n+=1; su+=x; sv+=y
        for dx,dy in ((1,0),(-1,0),(0,1),(0,-1)):
            nx,ny=x+dx,y+dy
            if (nx,ny) not in seen and 0<=nx<W and 0<=ny<H and src0.getpixel((nx,ny))[0]<110:
                seen.add((nx,ny)); q.append((nx,ny))
    return (su/n, sv/n)

def base(x, y, r=15):
    c = nearest_hole(*P(x,y), r)
    if c is None: return (x,y)
    return (KX1 - (c[1]-Y0)/S, KY0 + (c[0]-X0)/S)

def gen_dip(ref, bx, by, per):
    # rotated 90 deg: the 2.54 row runs along X (the board's correct
    # grid); the two rows are 15.24 apart along Y (the off grid, where
    # the socket pins get bent).
    for n in range(1, per+1): add(ref,n,(bx+(n-1)*2.54, by))
    for n in range(per+1, 2*per+1): add(ref,n,(bx+(2*per-n)*2.54, by+15.24))
gen_dip('RAM0',178.0,102.0,16); gen_dip('RAM1',178.0,122.0,16); gen_dip('CLOCK0',178.0,82.0,12)

def snap_rot_row(ref, pins, r=12):
    x0,y0 = PIN[(ref,str(pins[0]))]; c = nearest_hole(*P(x0,y0), r)
    if c is None: return
    rowy = KY0 + (c[0]-X0)/S
    for n in pins:
        x,y = PIN[(ref,str(n))]; c = nearest_hole(*P(x,y), r)
        if c is not None:
            PIN[(ref,str(n))] = (KX1 - (c[1]-Y0)/S, rowy)
for ref,per in (('RAM0',16),('RAM1',16),('CLOCK0',12)):
    snap_rot_row(ref, list(range(1,per+1)))
    snap_rot_row(ref, list(range(per+1,2*per+1)))
j1=base(243.84,59.73); rn=base(243.84,73.5)
for i in range(8):
    add('VICONN',2*i+2,(j1[0]+2.54*i,j1[1])); add('VICONN',2*i+1,(j1[0]+2.54*i,j1[1]+2.54))
    add('RPVI',i+1,(rn[0]+2.54*i,rn[1]))
add('RPVI',9,(rn[0]+8*2.54,rn[1]))
cp=base(231,45); add('CP','GND',cp); add('CP','TXD',(cp[0]+2.54,cp[1])); add('CP','RXD',(cp[0]+5.08,cp[1]))
CAPS={'CAP0':(240,100),'CAP1':(245,100),'CAP2':(250,100),'CAP3':(255,100),'CAP4':(260,100)}
for c,(x,y) in CAPS.items():
    b=base(x+1.0,y+2.5); add(c,1,b); add(c,2,(b[0]+2.54,b[1]))
b=base(240.0,120.0); add('RRST',1,b); add('RRST',2,(b[0]+2.54,b[1]))

def xy(node): return PIN[(node[0],str(node[1]))]

# ---------------------------------------------------------------
# per-sheet drawing
# ---------------------------------------------------------------
GROUP = sys.argv[2] if len(sys.argv) > 2 else 'addr'
im = src0.copy(); d = ImageDraw.Draw(im)

def seg(a,b,col=RED,w=3): d.line([P(*a),P(*b)],fill=col,width=w)
def tb(x,y,s,col=BLACK,f=FT):
    u,v=P(x,y); bb=d.textbbox((u,v),s,font=f)
    d.rectangle([bb[0]-2,bb[1]-1,bb[2]+2,bb[3]+1],fill=(255,255,255))
    d.text((u,v),s,fill=col,font=f)
def tbu(u,v,s,col=BLACK,f=FT):
    bb=d.textbbox((u,v),s,font=f)
    d.rectangle([bb[0]-2,bb[1]-1,bb[2]+2,bb[3]+1],fill=(255,255,255))
    d.text((u,v),s,fill=col,font=f)
def rect(x0,y0,x1,y1,col=BLUE,w=2):
    a,b=P(x0,y0),P(x1,y1)
    d.rectangle([min(a[0],b[0]),min(a[1],b[1]),max(a[0],b[0]),max(a[1],b[1])],outline=col,width=w)
def label(x,y,s,col=BLUE,f=FS): tb(x,y,s,col,f)
def dot(node,col=RED,r=3):
    u,v=P(*xy(node)); d.ellipse([u-r,v-r,u+r,v+r],fill=col)
def pwr(node,kind):
    u,v=P(*xy(node)); d.line([(u,v),(u,v+14)],fill=RED,width=3)
    d.line([(u-8,v+14),(u+8,v+14)],fill=RED,width=3)
    if kind: tbu(u-30,v+17,kind)
def net(name,nodes,w=3,at=None):
    pts=[xy(n) for n in nodes]
    for a,b in zip(pts,pts[1:]): seg(a,b,RED,w)
    for n in nodes:
        u,v=P(*xy(n)); d.ellipse([u-3,v-3,u+3,v+3],fill=RED)
    if at: tb(at[0],at[1],name)

def outline(ref,text,m=1.4):
    pts=[v for (r,p),v in PIN.items() if r==ref]
    xs=[q[0] for q in pts]; ys=[q[1] for q in pts]
    rect(min(xs)-m,min(ys)-m,max(xs)+m,max(ys)+m)
    label(min(xs)-m,min(ys)-m-2.0,text)
outline('RAM0','U1 SRAM'); outline('RAM1','U2 SRAM'); outline('CLOCK0','U3 nwX287')
outline('VICONN','J1 VI'); outline('RPVI','RPVI'); outline('RRST','R1 10k')
for c in CAPS: outline(c,c,0.9)
rect(230,29,260.8,47); label(230,27.8,'CP2102N')
for ref in ('RAM0','RAM1','CLOCK0'):
    a=P(*xy((ref,'1'))); d.ellipse([a[0]-7,a[1]-7,a[0]+7,a[1]+7],outline=RED,width=3)

for (ref,p),v in PIN.items():
    if ref in ('RAM0','RAM1','CLOCK0'):
        pi=int(p); u,vv=P(*v); uu,vv2=(u+6,vv-8) if pi<=16 else (u-6,vv-8)
        tbu(uu,vv2,str(pi),BLUE,font(13))
def plab(node):
    u,v=P(*xy(node)); tbu(u-15,v-7,str(node[1]),DARK,font(13))
for n in range(1,9): plab(('P15',n)); plab(('P16',n)); plab(('P19',n)); plab(('P12',n))
for n in (2,4,6,8,10,12): plab(('P6',n))
for n in (2,4,6,8,10,11,13,15,16,17,27,29,31): plab(('P5',n))
for n in (2,4,6,8,10,11): plab(('P11',n))
for n in (1,2,40): plab(('P33',n))
for i in range(8): plab(('VICONN',2*i+2)); plab(('RPVI',i+1)); plab(('P12',i+1))
for nd in [('CP','TXD'),('CP','RXD'),('U11',3),('U17',9),('U17',11),('JP2',1),('P21',2),('P21',4)]: dot(nd)

def trunk(name,hdr,hub_h,socks,hub_s):
    for n in hdr: seg(xy(n),hub_h,RED,2)
    seg(hub_h,hub_s,RED,9)
    for n in socks: seg(hub_s,xy(n),RED,2)
    tb((hub_h[0]+hub_s[0])/2, (hub_h[1]+hub_s[1])/2, name)

title = {'addr':'ADDRESS + /OE','data':'DATA + CONTROL','io':'VI + CONSOLE + SD','pwr':'POWER + BODGES'}[GROUP]
d.text((40,50), 'V1.1a PROTO WIRING - '+title, fill=RED, font=FB)
d.text((40,92), 'red = wire/rail; blue = part; every wire end is a hole circle.  Pin maps: proto-wiring-legend.md', fill=BLACK, font=F)

if GROUP == 'addr':
    trunk('A0-A7',[('P15',n) for n in range(1,9)],(172,133.5),
          [('RAM0',n) for n in (12,11,10,9,8,7,6,5)],(174,112))
    for sp in (12,11,10,9,8,7,6,5): net('', [('RAM0',sp),('RAM1',sp)], w=2)
    trunk('A8-A15',[('P16',n) for n in range(1,9)],(172,78),
          [('RAM0',n) for n in (27,26,23,25,4,28,3,31)],(174,112))
    for sp in (27,26,23,25,4,28,3,31): net('', [('RAM0',sp),('RAM1',sp)], w=2)
    net('/OE',[('RAM0',24),('RAM1',24)],w=2)
    net('A16',[('P11',2),('RAM0',2),('RAM1',2)],at=(64,35))
    net('A17',[('P11',4),('RAM0',30),('RAM1',30)],at=(64,32))
    net('A18',[('P11',6),('RAM0',1),('RAM1',1)],at=(64,29))
    net('/OE',[('P11',8),('RAM0',24),('RAM1',24)],at=(64,26))
elif GROUP == 'data':
    trunk('D0-D7',[('P19',n) for n in range(1,9)],(168,133.5),
          [('RAM0',n) for n in (13,14,15,17,18,19,20,21)],(174,112))
    for sp in (13,14,15,17,18,19,20,21): net('', [('RAM0',sp),('RAM1',sp)], w=2)
    for sp,rp in zip((13,14,15,17,18,19,20,21),range(4,12)):
        net('', [('RAM1',sp),('CLOCK0',rp)], w=2)
    net('/WE',[('P5',16),('RAM0',29)],at=(60,103)); net('',[('RAM0',29),('RAM1',29)],w=2)
    net('/CE0',[('P5',27),('RAM0',22)],at=(56,118))
    net('/CE1',[('P5',29),('RAM1',22)],at=(56,121))
    net('/AS',[('P5',17),('CLOCK0',14)],at=(86,112))
    net('/DS',[('P5',15),('CLOCK0',17)],at=(86,115))
    net('R/W',[('P5',13),('CLOCK0',15)],at=(86,118))
    net('/CS',[('P5',11),('CLOCK0',13)],at=(86,121))
    net('/RST',[('RRST',2),('CLOCK0',18)],at=(230,126))
    # ---- boot DIP / 74LS245 ----
    outline('SW3','SW3 8x2 DIP')
    for i in range(8): plab(('SW3',i+1)); plab(('SW3',16-i))
    outline('BUF0','BUF0 74LS245')
    for n in range(1,21): plab(('BUF0',n))
    outline('RPDIP','RPDIP 10k x8')
    for i in range(1,10): plab(('RPDIP',i))
    outline('ROE','ROE 10k')
    plab(('ROE',1)); plab(('ROE',2))
    # A nets: BUF0 A1-A8 (2-9), SW3 top 1-8, RN2 1-8
    for i in range(8):
        net('A%d'%i,[('BUF0',2+i),('SW3',1+i),('RPDIP',1+i)],w=2,
            at=(216.0,63.0+i*4.0) if i%2==0 else None)
    # SW3 bottom row (9-16) to GND; RN2-9 to 5V
    for i in range(8): pwr(('SW3',16-i),'GND')
    pwr(('RPDIP',9),'5V')
    # B nets: BUF0 B1-B8 (18-11) -> P19 D0-D7
    for i in range(8):
        net('D%d'%i,[('BUF0',18-i),('P19',1+i)],w=2,
            at=(222.0,110.0-i*3.0) if i==0 else None)
    # control pins
    pwr(('BUF0',1),'5V'); pwr(('BUF0',20),'5V'); pwr(('BUF0',10),'GND')
    net('DIP_OE_n',[('BUF0',19),('P7',18)],w=3,at=(120,112))
    net('',[('BUF0',19),('ROE',1)],w=2)
    pwr(('ROE',2),'3V3')
elif GROUP == 'io':
    for i in range(8):
        net(f'VI{i}',[('VICONN',2*i+2),('P12',i+1),('RPVI',i+1)],w=2,
            at=(184,62) if i==0 else None)
    net('TXD',[('CP','TXD'),('P6',12)],at=(150,60))
    net('RXD',[('CP','RXD'),('P6',10)],at=(150,57))
    net('CLK',[('P6',2),('P6',7)],at=(42,43))
    net('MISO',[('P6',4),('P6',1)],at=(42,40))
    net('MOSI',[('P6',6),('P6',9)],at=(42,37))
    net('CS',[('P6',8),('P11',10)],at=(44,45))
    a,b=P(72,154),P(188,72); n=max(1,int(((a[0]-b[0])**2+(a[1]-b[1])**2)**0.5/14))
    for i in range(0,n,2):
        t0,t1=i/n,min(1,(i+.6)/n)
        d.line([(a[0]+(b[0]-a[0])*t0,a[1]+(b[1]-a[1])*t0),
                (a[0]+(b[0]-a[0])*t1,a[1]+(b[1]-a[1])*t1)],fill=RED,width=3)
    tb(78,148,'16-pin ribbon: P3 even -> J1 even')
else:
    for n in (32,): pwr(('RAM0',n),'5V'); pwr(('RAM1',n),'5V')
    pwr(('CLOCK0',24),'5V'); pwr(('RRST',1),'5V')
    for c in CAPS: pwr((c,1),'5V'); pwr((c,2),'GND')
    pwr(('RAM0',16),'GND'); pwr(('RAM1',16),'GND')
    pwr(('CLOCK0',12),'GND'); pwr(('CLOCK0',16),'GND'); pwr(('CLOCK0',1),'GND')
    pwr(('CP','GND'),'GND'); pwr(('RPVI',9),'3V3')
    pwr(('P33',40),'5V'); pwr(('P33',1),'GND'); pwr(('P33',2),'3V3')
    net('pHLDA',[('U11',3),('U17',9)],w=4,at=(108,118))
    net('pHLDA',[('U17',11),('JP2',1)],w=4,at=(124,146))
    pwr(('U17',9),'10k GND')
    net('DIR',[('P5',31),('P21',2)],w=4,at=(104,72))
    net('2-4',[('P21',2),('P21',4)],w=4,at=(138,34))
    a,b=P(*PIN[('PB','R1a')]),P(*PIN[('PB','R1b')])
    d.line([a,b],fill=RED,width=4)
    d.line([(a[0],a[1]-18),((a[0]+b[0])/2,(a[1]+b[1])/2)],fill=RED,width=3)
    d.line([((a[0]+b[0])/2,(a[1]+b[1])/2),(b[0],b[1]+18)],fill=RED,width=3)
    tb(102,66,'lift U11-3; board R1 OUT')
    tb(96,156,'U17-11 -> JP2-1; no JP2 jumper')
    tb(52,100,'P5-2 buzzer -> JP15 (fit)')
    tb(33,110,'SW2 = FPGA display selector')

out = os.path.join(here, f'proto-wiring-{GROUP}.png')
im.save(out); print('wrote', out)

