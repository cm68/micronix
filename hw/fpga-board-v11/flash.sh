#!/bin/sh
# flash.sh - load a .jic into the module's EPCS16 through a USB Blaster.
#
# The EPCS16 is not on the JTAG chain.  The FPGA is first configured
# with Quartus's Serial Flash Loader design (sfl_ep4ce10.sof), which
# bridges the JTAG port to the Active Serial pins; only then can the
# programmer reach the flash.
#
# The chain on this module is glitchy for a moment after a programmer
# operation (the TAP reads 0xFFFFFFFF); every step therefore settles
# and re-scans first, and is retried.
#
#   flash.sh <file.jic>            program and verify
#   flash.sh --verify <file.jic>   verify only
#
# See FLASH.md.

Q=${QUARTUS:-$HOME/intelFPGA_lite/22.1std/quartus/bin}
DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SFL="$Q/../common/devinfo/programmer/sfl_ep4ce10.sof"
# The dongle is either the FTDI FT245R original ("FT245R USB FIFO") or a
# USB-Blaster II; cable.sh picks the name from lsusb/jtagconfig.  Set
# CABLE=... to override.
if [ -z "$CABLE" ]; then
    CABLE=$(QUARTUS="$Q" "$DIR/cable.sh") || exit 1
fi
[ -n "$CABLE" ] || { echo "flash.sh: no programmer found" >&2; exit 1; }

verify_only=no
if [ "$1" = "--verify" ]; then
    verify_only=yes
    shift
fi
JIC=$1
if [ -z "$JIC" ]; then
    echo "usage: $0 [--verify] <file.jic>" >&2
    exit 2
fi
if [ ! -f "$JIC" ]; then
    echo "flash.sh: no such file: $JIC" >&2
    exit 2
fi

settle() {
    sleep 2
    "$Q/jtagconfig" >/dev/null 2>&1 || true
}

# run <p|v> <file>: up to four attempts, settling first each time
run() {
    op=$1
    file=$2
    i=0
    while [ $i -lt 4 ]; do
        i=$((i + 1))
        settle
        if "$Q/quartus_pgm" -c "$CABLE" -m jtag -o "$op;$file"; then
            return 0
        fi
        echo "flash.sh: attempt $i failed; retrying" >&2
        sleep 2
    done
    return 1
}

if [ "$verify_only" = no ]; then
    run p "$SFL" || exit 1
    run p "$JIC" || exit 1
fi
run p "$SFL" || exit 1
run v "$JIC" || exit 1

echo "flash.sh: ok"
