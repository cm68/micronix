#!/usr/bin/env python3
# draw_proto_layout.py - placement/wiring drawing for the V1.1a proto area.
#
# Geometry is in board millimetres, taken from the V1.1a KiCad board:
# board 20.13,32.83 254.38x135.00; the proto field x 175-270, y 37-147.
# The point-to-point connections are in proto-netlist.md; this drawing is
# the placement and the bundles.
# Usage: python3 draw_proto_layout.py

import os
import math
from PIL import Image, ImageDraw, ImageFont

BX, BY, BW, BH = 20.13, 32.83, 254.38, 135.00
S = 6.1                      # px per mm
W, H = int(BW * S) + 90, int(BH * S) + 390
OX, OY = 45, 45              # px margin

def px(x, y):
    return (OX + (x - BX) * S, OY + (y - BY) * S)

def box(d, x0, y0, x1, y1, col, w=2):
    d.rectangle([px(x0, y0), px(x1, y1)], outline=col, width=w)

F = ImageFont.truetype('DejaVuSans.ttf', 13)
FS = ImageFont.truetype('DejaVuSans.ttf', 10)

def text(d, x, y, s, col=(0, 0, 0), anchor='la', f=F):
    d.text(px(x, y), s, fill=col, anchor=anchor, font=f)

def wire(d, pts, col, w=2, dash=0):
    p = [px(*q) for q in pts]
    if not dash:
        d.line(p, fill=col, width=w)
        return
    for a, b in zip(p, p[1:]):
        dx, dy = b[0] - a[0], b[1] - a[1]
        n = max(1, int(math.hypot(dx, dy) / dash))
        for i in range(n):
            t0, t1 = i / n, (i + 0.55) / n
            d.line([a[0] + dx * t0, a[1] + dy * t0,
                    a[0] + dx * t1, a[1] + dy * t1], fill=col, width=w)

im = Image.new('RGB', (W, H), 'white')
d = ImageDraw.Draw(im)

BLUE = (40, 60, 170)
RED = (190, 30, 30)
GREEN = (0, 140, 60)
PURPLE = (130, 40, 150)
ORANGE = (210, 120, 0)
GREY = (150, 150, 150)

# ---- board and proto field -------------------------------------------
box(d, BX, BY, BX + BW, BY + BH, (90, 90, 90), 2)

# faint 2.54 mm hole grid through the proto field
gx = 175.26
while gx <= 270.0:
    gy = 37.4
    while gy <= 147.0:
        d.ellipse([px(gx, gy)[0] - 1, px(gx, gy)[1] - 1,
                   px(gx, gy)[0] + 1, px(gx, gy)[1] + 1], fill=GREY)
        gy += 2.54
    gx += 2.54

HDR = {
    'P33': (175.3, 36.4, 227.3, 41.4),
    'P61': (173.9, 53.4, 207.2, 58.7),
    'P62': (174.1, 58.8, 207.4, 64.1),
    'P43': (174.4, 137.8, 207.7, 143.1),
    'P12': (159.1, 67.8, 162.9, 91.6),
    'P16': (166.7, 67.9, 170.5, 91.5),
    'P17': (159.4, 95.7, 163.2, 119.7),
    'P19': (163.2, 123.4, 167.0, 146.9),
    'P15': (167.5, 123.4, 171.3, 146.8),
    'P5':  (43.9, 106.1, 75.2, 109.6),
    'P6':  (32.9, 46.1, 64.2, 49.6),
    'P11': (48.1, 34.2, 63.6, 41.7),
    'P3':  (64.7, 151.9, 87.0, 156.8),
    'P20': (150.8, 33.2, 172.6, 62.0),
}
for k, (x0, y0, x1, y1) in HDR.items():
    box(d, x0, y0, x1, y1, BLUE)
    if k in ('P61', 'P62', 'P43'):
        text(d, x0 - 1, y0 - 1, k, BLUE, anchor='ra')
    else:
        text(d, x1 + 1, y0 - 1, k, BLUE)

text(d, 47.0, 28.5, 'P11  A16-2, A17-4, A18-6, /OE-8', BLUE)
text(d, 43.0, 121.0, 'P5  /WE-16, /CE1-29, /CE0-27', BLUE)
text(d, 43.0, 124.5, '    RTC 17/15/13/11  DIP 19/21/23/25', BLUE)
text(d, 66.0, 160.5, 'P3  VI0-VI7 on even pins', BLUE)
text(d, 151.0, 29.0, 'P20 microSD adaptor (onboard)', BLUE)
text(d, 178.0, 34.5, 'P33  1 GND   2 3V3   40 5V', GREEN)

# ---- parts -----------------------------------------------------------
parts = {
    'U1': (214.0, 48.0, 229.4, 88.6),
    'U2': (238.0, 48.0, 253.4, 88.6),
    'U3': (238.0, 96.0, 253.4, 124.0),
    'J1': (178.0, 67.0, 198.4, 77.0),
    'RN1': (178.0, 84.0, 201.0, 87.0),
    'CP2102N': (230.0, 29.0, 260.8, 47.0),
    'SW1': (178.0, 104.0, 188.0, 110.0),
    'R1': (240.0, 128.0, 243.0, 131.0),
    'C1': (231.0, 50.0, 234.0, 55.0),
    'C2': (231.0, 80.0, 234.0, 85.0),
    'C3': (255.0, 50.0, 258.0, 55.0),
    'C4': (255.0, 80.0, 260.0, 88.0),
    'C6': (255.0, 100.0, 258.0, 105.0),
}
for k, (x0, y0, x1, y1) in parts.items():
    box(d, x0, y0, x1, y1, RED, 2)
    if (k.startswith('C') and k != 'CP2102N') or k == 'R1':
        text(d, x1 + 1, y0 - 1, k, RED)
    if k in ('U1', 'U2', 'U3', 'J1', 'RN1'):
        # pin 1 dot at the top-left
        d.ellipse([px(x0, y0)[0] - 3, px(x0, y0)[1] - 3,
                   px(x0, y0)[0] + 3, px(x0, y0)[1] + 3], fill=RED)

text(d, 175.0, 90.0, 'U1, U2: IS61C5128 512Kx8 sockets (DIP-32)', RED)
text(d, 239.0, 92.0, 'U3: nwX287 RTC (DIP-24)', RED)
text(d, 179.0, 70.0, 'J1 2x8 IDC', RED)
text(d, 179.0, 73.0, 'VI ribbon', RED)
text(d, 179.0, 84.6, 'RN1 10k x8', RED)
text(d, 231.0, 31.0, 'CP2102N Friend', RED)
text(d, 231.0, 34.0, 'USB-C at top edge', RED)
text(d, 179.0, 101.5, 'SW1 boot DIP', RED)
text(d, 244.0, 128.0, 'R1 10k', RED)
text(d, 256.0, 100.0, 'C6', RED)

# ---- bundles ---------------------------------------------------------
# A0-A15: P15/P16 -> both SRAM sockets
GADDR = [(169.4, 146.8), (169.4, 149.5), (208.5, 149.5), (208.5, 44.0),
         (238.0, 44.0)]
wire(d, GADDR, GREEN, 2)
wire(d, [(170.5, 80.0), (208.5, 80.0)], GREEN, 2)
text(d, 201.0, 118.0, 'A0-A15', GREEN)
# A16-A18 and /OE: P11 -> sockets
wire(d, [(63.6, 41.7), (208.5, 41.7), (208.5, 44.0)], GREEN, 2, dash=7)
# D0-D7: P19 -> both sockets and the RTC
wire(d, [(165.1, 146.9), (165.1, 151.5), (211.5, 151.5), (211.5, 46.0),
         (238.0, 46.0)], ORANGE, 2)
wire(d, [(253.4, 88.6), (253.4, 96.0)], ORANGE, 2)
text(d, 212.5, 132.0, 'D0-D7 (U1, U2, U3 AD0-AD7)', ORANGE)
# VI: J1 even pins -> P12 pins 1-8
wire(d, [(178.0, 72.0), (162.9, 72.0)], PURPLE, 2)
text(d, 168.0, 75.0, 'VI0-VI7', PURPLE)
# VRTC controls: P5 11-17 -> U3
wire(d, [(75.2, 108.0), (205.0, 108.0), (205.0, 110.0), (238.0, 110.0)],
     RED, 2, dash=7)
text(d, 205.5, 112.0, '/AS /DS R/W /CS', RED)
# boot DIP: SW1 -> P5 19-25
wire(d, [(178.0, 107.0), (75.2, 107.0)], PURPLE, 2, dash=7)
# UART: P6 -> CP2102N at the top edge
wire(d, [(64.2, 48.0), (200.0, 48.0), (200.0, 44.0), (230.0, 44.0)],
     GREEN, 2, dash=7)
text(d, 120.0, 52.0, 'UART TX/RX', GREEN)
# power taps
wire(d, [(226.0, 41.4), (226.0, 45.0)], GREEN, 1)
wire(d, [(177.8, 41.4), (177.8, 45.0)], GREEN, 1)
text(d, 227.0, 44.0, '5V', GREEN)
text(d, 178.8, 44.0, 'GND/3V3', GREEN)

# ---- far-header flying wires summary ---------------------------------
text(d, 86.0, 58.0, 'flying wires to the far headers:', (60, 60, 60))
rows = [
    ('A16, A17, A18, /OE', '-> P11 pins 2, 4, 6, 8', BLUE),
    ('/WE, /CE0, /CE1',    '-> P5 pins 16, 27, 29', BLUE),
    ('RTC /AS, /DS, R/W, /CS', '-> P5 pins 17, 15, 13, 11', RED),
    ('Boot DIP 1-4',       '-> P5 pins 19, 21, 23, 25', PURPLE),
    ('CP2102N TXD / RXD',  '-> P6 pins 12 / 10', GREEN),
]
for i, (a, b, c) in enumerate(rows):
    y = 64.0 + i * 6.0
    text(d, 90.0, y, a, c)
    text(d, 132.0, y, b, c)

# ---- VI ribbon P3 -> J1 ---------------------------------------------
wire(d, [(87.0, 154.0), (110.0, 150.0), (170.0, 90.0), (178.0, 74.0)],
     PURPLE, 2, dash=9)
text(d, 108.0, 158.0, '16-pin VI ribbon P3 -> J1', PURPLE)

# ---- legend ----------------------------------------------------------
ly = BY + BH + 6
d.rectangle([px(BX, ly)[0], px(BX, ly)[1] - 16,
             px(BX, ly)[0] + 860, px(BX, ly)[1] + 310],
            outline=(120, 120, 120))
text(d, BX + 2, ly + 1,
     'V1.1a proto placement: blue = board headers, red = new parts, '
     'dot = pin 1; solid = short bundle, dashed = flying wire', (0, 0, 0))
text(d, BX + 2, ly + 8, 'netlist: proto-netlist.md', (60, 60, 60))
groups = [
    ('P15 pins 1-8', 'A0-A7, out (U33)'),
    ('P16 pins 1-8', 'A8-A15, out (U34)'),
    ('P19 pins 1-8', 'D0-D7, bidirectional (U15); U3 AD0-7 tap here'),
    ('P12 pins 1-8', 'VI0-VI7, in (U32)'),
    ('P5', '/WE-16, /CE0-27, /CE1-29; RTC 17/15/13/11; DIP 19/21/23/25'),
    ('P6', 'UART RX-12, TX-10; SD on 2/4/6/8 (onboard)'),
]
for i, (a, b) in enumerate(groups):
    y = ly + 14 + i * 6
    text(d, BX + 4, y, a, BLUE)
    text(d, BX + 34, y, b, (0, 0, 0))

here = os.path.dirname(os.path.abspath(__file__))
im.save(os.path.join(here, 'proto-layout.png'))
print('wrote', os.path.join(here, 'proto-layout.png'), im.size)
