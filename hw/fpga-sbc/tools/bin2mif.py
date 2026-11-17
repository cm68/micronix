#!/usr/bin/env python3
"""Convert a monitor or selector binary to a Quartus MIF.

The depth is the file size, which must be a power-of-two number of
bytes of at least 1 KB (rom2k is 2048, the V1.1 selector is 4096).
"""
import sys

def main():
    if len(sys.argv) != 3:
        sys.exit("usage: bin2mif.py mon500.bin mon500.mif")
    src, dst = sys.argv[1], sys.argv[2]
    with open(src, "rb") as f:
        data = f.read()
    depth = len(data)
    if depth < 1024 or depth & (depth - 1):
        sys.exit(f"{src}: size {depth} is not a power of two >= 1024")
    digits = max(4, len(f"{depth - 1:X}"))
    with open(dst, "w") as f:
        f.write("WIDTH=8;\n")
        f.write(f"DEPTH={depth};\n")
        f.write("ADDRESS_RADIX=HEX;\n")
        f.write("DATA_RADIX=HEX;\n")
        f.write("CONTENT BEGIN\n")
        for i, b in enumerate(data):
            f.write(f"{i:0{digits}X} : {b:02X};\n")
        f.write("END;\n")

if __name__ == "__main__":
    main()
