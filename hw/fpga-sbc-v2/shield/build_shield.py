#!/usr/bin/env python3
# build_shield.py - generate shield.kicad_pcb from the S100Computers
# FPGA Shield #0 board.
#
# Run inside the KiCad flatpak, whose pcbnew Python and footprint
# libraries are used here:
#
#   flatpak run --command=python3 org.kicad.KiCad build_shield.py
#
# Fetch Shield_0_Board.zip from the V2 page, unzip it beside this
# script, and convert the board to the current KiCad format first:
#
#   kicad-cli pcb upgrade "FPGA Shield_0 Board.kicad_pcb"
#
# The converted board is read as shield0.kicad_pcb next to this file.
#
# The script loads the new footprints BEFORE any Remove: in this
# pcbnew build a board Remove poisons the IO plugin and later
# footprint/pad lookups fail.  All pad edits therefore happen before
# the prototype grid and its copper are dropped.

import os
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
BASE = os.path.join(HERE, 'shield0.kicad_pcb')
OUT = os.path.join(HERE, 'shield.kicad_pcb')
LIB = '/app/extensions/Library/footprints'

b = pcbnew.LoadBoard(BASE)

def fp_load(lib, name):
    fp = pcbnew.FootprintLoad(os.path.join(LIB, lib), name)
    if fp is None:
        raise SystemExit('no footprint ' + lib + ':' + name)
    return fp

LOADED = {
    'U1': fp_load('Package_DIP.pretty', 'DIP-32_W15.24mm_Socket'),
    'U2': fp_load('Package_DIP.pretty', 'DIP-32_W15.24mm_Socket'),
    'U3': fp_load('Package_DIP.pretty', 'DIP-20_W7.62mm_Socket'),
    'J1': fp_load('Connector_IDC.pretty', 'IDC-Header_2x08_P2.54mm_Vertical'),
    'RN1': fp_load('Resistor_THT.pretty', 'R_Array_SIP9'),
    'C1': fp_load('Capacitor_THT.pretty', 'C_Disc_D3.0mm_W1.6mm_P2.50mm'),
    'C2': fp_load('Capacitor_THT.pretty', 'C_Disc_D3.0mm_W1.6mm_P2.50mm'),
    'C3': fp_load('Capacitor_THT.pretty', 'C_Disc_D3.0mm_W1.6mm_P2.50mm'),
    'C4': fp_load('Capacitor_THT.pretty', 'C_Disc_D5.0mm_W2.5mm_P5.00mm'),
    'C5': fp_load('Capacitor_THT.pretty', 'C_Disc_D3.0mm_W1.6mm_P2.50mm'),
}

conn = {f.GetReference(): f for f in b.GetFootprints()}

# nets: reuse the board's power nets
nets = {}
ALIAS = {'+5V': 'VCC', '+3V3': '/VCC33'}

def net(name):
    name = ALIAS.get(name, name)
    if name not in nets:
        n = None
        try:
            n = b.FindNet(name)
        except Exception:
            n = None
        if n is None:
            n = pcbnew.NETINFO_ITEM(b, name)
            b.Add(n)
        nets[name] = n
    return nets[name]

def add(key, ref, value, x, y, rot=0):
    fp = LOADED[key]
    fp.SetReference(ref)
    fp.SetValue(value)
    fp.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(x), pcbnew.FromMM(y)))
    fp.SetOrientationDegrees(rot)
    b.Add(fp)
    return fp

U1 = add('U1', 'U1', 'IS61C5128AS socket', 190, 90)
U2 = add('U2', 'U2', 'IS61C5128AS socket', 225, 90)
U3 = add('U3', 'U3', '74LVC245', 248, 105)
J1 = add('J1', 'J1', 'VI ribbon', 180, 130)
RN1 = add('RN1', 'RN1', '10k x8', 210, 132)
C1 = add('C1', 'C1', '0.1uF', 190, 60)
C2 = add('C2', 'C2', '0.1uF', 225, 60)
C3 = add('C3', 'C3', '0.1uF', 200, 60)
C4 = add('C4', 'C4', '10uF', 252, 132)
C5 = add('C5', 'C5', '0.1uF', 185, 60)

def pad(fp, num, name):
    p = fp.FindPadByNumber(str(num))
    if p is None:
        raise SystemExit('no pad %s on %s' % (num, fp.GetReference()))
    p.SetNet(net(name))

P16, P15, P11, P19, P17, P60 = (conn['P16'], conn['P15'], conn['P11'],
                                conn['P19'], conn['P17'], conn['P60'])

for i in range(8):
    pad(P16, i + 1, 'A%d' % i)
    pad(P15, i + 1, 'A%d' % (i + 8))

# P11: the free direct-3.3V balls; 2,4,5,6,8 are shared with P19
p11_use = {1: 'A16', 3: 'A17', 7: 'A18', 9: 'A19',
           10: '/OE', 11: '/WE', 12: '/CE0', 13: '/CE1', 14: 'DIR'}
for pin, name in p11_use.items():
    pad(P11, pin, name)

# P19: 1-3 are the direct data pins, 4-8 the level-shifted D3-D7
for i in range(8):
    pad(P19, i + 1, 'D%d' % i)
for i in range(8):
    pad(P17, i + 1, 'VI%d' % i)
pad(P60, 11, '+3V3')
pad(P60, 12, '+3V3')
pad(P60, 13, '+5V')
pad(P60, 14, '+5V')
pad(P60, 15, 'GND')
pad(P60, 16, 'GND')

jedec = {1: 'A18', 2: 'A16', 3: 'A14', 4: 'A12', 5: 'A7', 6: 'A6',
         7: 'A5', 8: 'A4', 9: 'A3', 10: 'A2', 11: 'A1', 12: 'A0',
         13: 'D0S', 14: 'D1S', 15: 'D2S', 16: 'GND', 17: 'D3',
         18: 'D4', 19: 'D5', 20: 'D6', 21: 'D7', 22: '/CE0', 23: 'A10',
         24: '/OE', 25: 'A11', 26: 'A9', 27: 'A8', 28: 'A13',
         29: '/WE', 30: 'A17', 31: 'A15', 32: '+5V'}
for i in range(1, 33):
    pad(U1, i, jedec[i])
    pad(U2, i, jedec[i])
U2.FindPadByNumber('22').SetNet(net('/CE1'))

# 74LVC245: A1-A3 = the P19-side data, B1-B3 = the SRAM-side data
pad(U3, 1, 'DIR')
pad(U3, 19, 'GND')
pad(U3, 20, '+3V3')
pad(U3, 10, 'GND')
for i in range(3):
    pad(U3, 2 + i, 'D%d' % i)
    pad(U3, 18 - i, 'D%dS' % i)

# ribbon: even pins = VI0-VI7
for i in range(8):
    pad(J1, 2 * (i + 1), 'VI%d' % i)
# pull-ups
for i in range(8):
    pad(RN1, i + 1, 'VI%d' % i)
pad(RN1, 9, '+5V')
# decoupling
for c, rail in ((C1, '+5V'), (C2, '+5V'), (C3, '+3V3'), (C5, '+5V')):
    pad(c, 1, rail)
    pad(c, 2, 'GND')
pad(C4, 1, '+5V')
pad(C4, 2, 'GND')

# last: drop the prototype grid, the LED bits and the Shield_0 copper
for f in list(conn.values()):
    r = f.GetReference()
    if f.GetValue() == 'CONN_30X2' or r in ('D1', 'K1', 'RR1', 'P53',
                                            'C1', 'C7', 'C9', 'C10'):
        b.Remove(f)
for t in list(b.GetTracks()):
    b.Remove(t)

pcbnew.SaveBoard(OUT, b)
print('saved', OUT, 'footprints', len(b.GetFootprints()),
      'nets', b.GetNetCount())
