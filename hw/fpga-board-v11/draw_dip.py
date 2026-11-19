#!/usr/bin/env python3
# draw_dip.py - the boot DIP / 74LS245 block onto the P19 data bus.
from PIL import Image, ImageDraw, ImageFont
W,H=1800,1250
im=Image.new('RGB',(W,H),'white'); d=ImageDraw.Draw(im)
try:
    F=ImageFont.truetype('DejaVuSans.ttf',26); FB=ImageFont.truetype('DejaVuSans-Bold.ttf',34)
    FS=ImageFont.truetype('DejaVuSans.ttf',21); FT=ImageFont.truetype('DejaVuSans.ttf',18)
except Exception:
    F=FB=FS=FT=ImageFont.load_default()
RED=(210,0,0); BLUE=(0,60,170); BLK=(20,20,20)
def t(x,y,s,f=F,c=BLK): d.text((x,y),s,fill=c,font=f)
def box(x0,y0,x1,y1,c=BLUE): d.rectangle([x0,y0,x1,y1],outline=c,width=3)
def wire(a,b,c=RED,w=3): d.line([a,b],fill=c,width=w)
def pin(x,y,s): d.text((x-18,y-9),s,fill=BLUE,font=FT)

t(40,30,'V1.1a BOOT DIP: 8-position SW3 -> 74LS245 U4 -> P19 D0-D7',FB,RED)
t(40,80,'switch ON reads 0; OFF reads 1.  Position 1 = bit0 ... position 8 = bit7.',F)
t(40,112,'Bits 2-7 are the monitor boot enables: 0x04, 0x08, 0x10, 0x20, 0x40, 0x80.',F)

# SW3
t(60,170,'SW3 8-pos DIP',FS,BLUE); box(60,200,60+8*40,260)
for i in range(8):
    x=80+i*40; d.rectangle([x-12,220,x+12,240],outline=BLK,width=2)
    t(x-8,265,str(i+1),FT,BLK)
d.text((60,290),'common',fill=BLK,font=FT); d.line([(60,205),(45,205)],fill=BLK,width=2)
t(5,205,'GND',FT,BLK)

# RN2
t(470,170,'RPDIP 10k x8 -> 5V',FS,BLUE); box(470,200,470+8*40,240)
for i in range(8): d.ellipse([490+i*40,212,506+i*40,228],outline=BLK,width=2)
t(470,255,'pin 9 -> 5V',FT,BLK)

# U4
U0X,U0Y=700,330; box(U0X,U0Y,U0X+220,U0Y+220)
t(U0X,U0Y-32,'BUF0 74LS245',FS,BLUE)
left=[(U0X-30,U0Y+20+i*20) for i in range(10)]
right=[(U0X+250,U0Y+20+i*20) for i in range(10)]
for i,p in enumerate(left): pin(p[0],p[1],str(i+1))
for i,p in enumerate(right): pin(p[0],p[1],str(20-i))

# DIP bits into A1-A8 (pins 2-9)
for i in range(8):
    wire((80+i*40,200),(U0X-30,U0Y+40+i*20))
    t(80+i*40-4,U0Y+40+i*20-24,'bit%d'%i,FT,RED)
# RN2 taps
for i in range(8):
    wire((490+i*40,200),(U0X-30,U0Y+40+i*20))
d.line([(490,240),(490,300)],fill=BLK,width=2); t(500,300,'5V',FT,BLK)

# DIR, /OE, VCC, GND
wire((U0X-30,U0Y+20),(660,U0Y+20)); t(600,U0Y+2,'DIR=5V',FT,RED)
wire((U0X+250,U0Y+40),(1010,U0Y+40)); t(1015,U0Y+32,'/OE <- K15 (P7-18)',FT,RED)
wire((U0X+250,U0Y+20),(1010,U0Y+20)); t(1015,U0Y+2,'VCC=5V',FT,RED)
wire((U0X-30,U0Y+200),(660,U0Y+200)); t(600,U0Y+182,'GND',FT,RED)
# R2 pull-up on the /OE net
d.line([(940,U0Y+40),(940,U0Y+90)],fill=RED,width=3)
d.rectangle([928,U0Y+90,952,U0Y+115],outline=RED,width=2); t(960,U0Y+95,'ROE 10k',FT,RED)
t(960,U0Y+122,'to 3.3V',FT,RED)

# B side -> P19 D0-D7
t(1130,200,'P19 D0-D7',FS,BLUE); box(1130,230,1210,430)
for i in range(8):
    y=U0Y+60+i*20
    wire((U0X+250,y),(1130,240+i*20))
    t(1150,240+i*20-9,'D%d'%i,FT,BLK)
    t(1095,y-24,'B%d'%i,FT,RED)

t(40,700,'P19 is the 5 V side of U15.  The FPGA holds the CPU, drives /OE low,',F)
t(40,734,'waits for the RTC bridge to be idle, samples the bus through U15 and',F)
t(40,768,'latches the byte as the MPZ80 switch register at 0x402.',F)
t(40,820,'Do not let the DIP buffer drive while an SRAM or the RTC owns the bus;',F)
t(40,854,'the reset sample holds the CPU and waits for rtc_busy.',F)
im.save('/vault/src/micronix/hw/fpga-board-v11/proto-wiring-dip.png')
print('wrote proto-wiring-dip.png')
