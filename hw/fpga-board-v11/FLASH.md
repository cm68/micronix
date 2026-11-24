# Loading a design into the module's configuration flash

The CoreEP4CE10 carries an **EPCS16** on its Active Serial pins.  That
part is what the FPGA reads at every power-up, so it is the persistent
image; a design loaded over JTAG into SRAM is gone when the power goes
away.

The EPCS16 is **not on the JTAG chain**.  The USB Blaster only reaches
the FPGA's TAP, so the flash is written indirectly: Quartus first loads
a small **Serial Flash Loader** design (`sfl_ep4ce10.sof`, shipped with
Quartus) into the FPGA's SRAM, and that design drives DCLK/nCSO/data to
program or verify the flash.  The makefiles below do this in order.

## Host setup, once

- Quartus Prime Lite 22.1 (the paths below assume
  `~/intelFPGA_lite/22.1std/quartus/bin`; override with `QUARTUS=`).
- The Blaster must be usable by your user:

```
# /etc/udev/rules.d/51-usbblaster.rules
SUBSYSTEM=="usb", ATTR{idVendor}=="09fb", ATTR{idProduct}=="6001", MODE="0664", GROUP="plugdev"
SUBSYSTEM=="usb", ATTR{idVendor}=="09fb", ATTR{idProduct}=="6002", MODE="0664", GROUP="plugdev"
SUBSYSTEM=="usb", ATTR{idVendor}=="09fb", ATTR{idProduct}=="6003", MODE="0664", GROUP="plugdev"
```

```
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=usb --attr-match=idVendor=09fb
```

Without the rule `jtagd` reports *Insufficient port permissions*.  The
chain is then visible as:

```
$ jtagconfig
1) FT245R USB FIFO [3-1]
  020F10DD   10CL006(Y|Z)/10CL010(Y|Z)/..
```

The IDCODE is shared between the EP4CE10 and the Cyclone 10 LP parts;
the EP4CE10 image configures and programs normally.

Two dongles are supported, and their Quartus names differ:

| dongle | `lsusb` | Quartus cable name |
|---|---|---|
| original USB-Blaster (FTDI FT245R) | `09fb:6001`, iProduct `FT245R USB FIFO` | `FT245R USB FIFO` |
| USB-Blaster II | `09fb:6010` (older `6002`/`6003`) | `USB-Blaster II` |

`cable.sh` reads `lsusb`, confirms the exact name with `jtagconfig`, and
prints it; the makefiles and `flash.sh` both use it, so either dongle
works with no changes.  Set `CABLE=` (make variable or environment) to
force a name.  Note the FT245R unit is **not** accepted as
`USB-Blaster`: Quartus answers *Error 213013: Programming hardware
cable not detected*.

## The make targets

Both the machine and the board self-test have the same targets:

```
make program   # .sof into SRAM.  Volatile: lost at power-off.
make flash     # build .sof -> .jic, load the SFL, program the EPCS16, verify.
make verify    # load the SFL, verify the EPCS16 against the .jic.
```

`make flash` is the one to use for a module that will run away from
the host.  The recipe converts the `.sof` to a `.jic` if needed and
calls `flash.sh`, which runs, in order:

```
quartus_cpf -c -d EPCS16 -s EP4CE10 ....sof ....jic          # make
sfl_ep4ce10.sof -> FPGA over JTAG                            # the loader
jtagconfig                                                    # settle the chain
the .jic -> the EPCS16 through the loader (erase + program)
sfl_ep4ce10.sof -> FPGA again                                 # fresh loader
jtagconfig
the .jic <-> the EPCS16 (verify)
```

Two odd things are deliberate:

- **The loader is loaded explicitly.**  The command-line `.jic` flow's
  own flash-loader bring-up is unreliable here; without the explicit
  load the programmer fails within a second with *Flash Loader IP not
  loaded on device 1*.  Verify needs a fresh loader, so it is loaded
  twice.
- **Each step settles and is retried.**  The chain on this module
  reads `0xFFFFFFFF` for a moment after a programmer operation; two
  seconds plus a `jtagconfig` clears it.  `flash.sh` makes up to four
  attempts per step.

`make verify` runs only the loader and the verify.

To force a rebuild of the source as well, delete `output_files/v11.sof`
or run `make -B flash`.

## The images

| project | volatile | persistent | what it is |
|---|---|---|---|
| `fpga-board-v11/` | `output_files/v11.sof` | `output_files/v11.jic` | the Micronix machine |
| `fpga-board-v11/selftest/` | `output_files/selftest.sof` | `output_files/selftest.jic` | board test: D1-D8 flash, buzzer, SW2 on the module LEDs |
| `fpga-board-v11/modtest/` | `output_files/modtest.sof` | `output_files/modtest.jic` | module alone: its four LEDs flash |

## Behaviour on the board

- **Power-up** configures the FPGA from the EPCS16 with no host
  involved.  The reset button does **not** reload the configuration;
  it only resets the logic.  Only a power cycle (or a new flash) reloads.
- The module's own four LEDs (D12/C11/B10/B7) mirror **SW2** live in
  every design: moving a switch shows immediately.  In the machine the
  8-bit bar shows the selected diagnostic source and the four module
  LEDs show the selector value.
- This flash is the Waveshare factory demo's resting place; writing an
  image replaces it.  Re-download the demo from Waveshare if it is ever
  wanted back.

## Troubleshooting

| message | meaning / action |
|---|---|
| *Insufficient port permissions* | the udev rule above is missing or not reloaded |
| *no Altera USB Blaster found* | `cable.sh` saw no `09fb` device in `lsusb`; plug the dongle in or set `CABLE=` |
| *Configuration succeeded* but the design never runs (dark LEDs) | the module's supply is insufficient — configuration over JTAG draws little, the running design draws more; check the 5 V rail under load |
| *Flash Loader IP not loaded on device 1* | the SFL was not running; `make flash` pre-loads it, or re-run |
| *CONF_DONE pin failed to go high* | configure failed; retry, then check module power, nCONFIG and nCE |
| *Can't scan JTAG chain* | cable/chain glitch; re-run `jtagconfig`, replug if needed |
| *Scheduler...* / IDCODE shows 10CL010 | cosmetic: 0x020F10DD is shared by EP4CE10 and 10CL010 |
