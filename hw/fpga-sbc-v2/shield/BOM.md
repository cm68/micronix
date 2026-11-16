# Shield bill of materials

| qty | ref | part | notes |
|---|---|---|---|
| 1 | U1, U2 | 32-pin DIP socket, 15.24 mm row spacing | for the SRAM adapters |
| 2 | U1, U2 | ISSI IS61C5128AS-25TLI, 512K×8, 5 V, 25 ns | 1 MB total |
| 2 | U1, U2 | 32-pin 1.27 mm DIP-to-SMT adapter | Mill-Max 3128-1-00-15-00-00-08-0 pins |
| 1 | U3 | 74LVC245, DIP-20 socket | 3-bit data receiver, VCC 3.3 V |
| 1 | J1 | 2×8 IDC box header, 2.54 mm | VI ribbon |
| 1 | J1 | 16-pin ribbon cable, 2×8 sockets both ends | shield to V2 P3 |
| 1 | RN1 | 10 kΩ ×8 bussed resistor network, SIP-9 | VI pull-ups |
| 4 | C1, C2, C3, C5 | 0.1 µF ceramic | decoupling |
| 1 | C4 | 10 µF | bulk |
| 1 | — | FPGA Shield #0 board (bare) | outline and V2 connectors |
| 6 | P16, P15, P11, P19, P17, P60 | 8-pin / 8×2 pin headers | the V2 mating connectors used |
| — | P12, P65, P4, P21, P22, P23, P30, P31, P36, P61, P10 | 8-pin / 8×2 / 4×2 headers | optional; populate for mechanical alignment |

Notes:

- The two SRAMs are 32-pin TSOPs; they are not soldered to the shield
  directly.  Mount each on the adapter and plug it into the DIP
  socket, as in the Zen Room S-100 build.
- U3 is powered from the V2's 3.3 V rail (P60 pins 11/12); the SRAMs
  and RN1 from the 5 V rail (P60 pins 13/14).
- No level shifter is needed for the address/control lines: they are
  3.3 V and the 5 V SRAM inputs accept 3.3 V TTL.
