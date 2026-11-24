#!/bin/sh
# cable.sh - print the Quartus programming-hardware name of the attached
# USB Blaster, or exit 1 if none is present.
#
# CABLE overrides detection.  Otherwise lsusb identifies the dongle and
# jtagconfig supplies the exact name quartus_pgm accepts:
#
#   09fb:6001, iProduct "FT245R USB FIFO" -> "FT245R USB FIFO"
#       (the FTDI-based original Blaster used here; Quartus rejects the
#        generic name "USB-Blaster" for this clone with Error 213013)
#   09fb:6010, 6002, 6003                -> "USB-Blaster II"
#
# The cable name goes to stdout; a one-line description to stderr.

Q=${QUARTUS:-$HOME/intelFPGA_lite/22.1std/quartus/bin}

if [ -n "$CABLE" ]; then
    echo "cable.sh: CABLE override -> $CABLE" >&2
    printf '%s\n' "$CABLE"
    exit 0
fi

dev=$(lsusb -d 09fb: 2>/dev/null | head -1)
if [ -z "$dev" ]; then
    echo "cable.sh: no Altera USB Blaster found (lsusb has no 09fb device)" >&2
    exit 1
fi

# jtagconfig is authoritative: it prints the attached hardware as
#   1) FT245R USB FIFO [3-1]
# Strip the index and the [bus-port] suffix.
name=$("$Q/jtagconfig" 2>/dev/null |
       sed -n 's/^[0-9]*) //p' |
       head -1 |
       sed 's/ \[[^]]*\]$//')
if [ -n "$name" ]; then
    echo "cable.sh: $dev -> \"$name\"" >&2
    printf '%s\n' "$name"
    exit 0
fi

# Fallback: map by USB ID.
case "$dev" in
    *09fb:6010*|*09fb:6002*|*09fb:6003*)
        name="USB-Blaster II" ;;
    *09fb:6001*)
        prod=$(lsusb -v -d 09fb:6001 2>/dev/null |
               sed -n 's/^ *iProduct *[0-9]* //p' | head -1)
        case "$prod" in
            *FT245*)       name="FT245R USB FIFO" ;;
            *USB-Blaster*) name="USB-Blaster" ;;
            *) echo "cable.sh: 09fb:6001 with unknown product string; set CABLE=" >&2
               exit 1 ;;
        esac ;;
    *)
        echo "cable.sh: unsupported programmer: $dev" >&2
        exit 1 ;;
esac

echo "cable.sh: $dev -> \"$name\"" >&2
printf '%s\n' "$name"
