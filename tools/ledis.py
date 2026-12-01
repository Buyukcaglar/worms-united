"""Disassemble a range of an LE program:  python tools/ledis.py EXE START LEN
START as a link-time address, or as a run-time one (0x400000 and up: the image as the runtime relocates it)."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from le import LEImage
import capstone
a, n = int(sys.argv[2], 16), int(sys.argv[3], 16)
img = LEImage.load(sys.argv[1], 0x3F0000 if a >= 0x400000 else 0)
cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
fx = {f.site: f.target for f in img.fixups}
for x in cs.disasm(img.read(a, n), a):
    f = [hex(fx[s]) for s in range(x.address, x.address + x.size) if s in fx]
    print(f"{x.address:x}: {x.bytes.hex():<24} {x.mnemonic} {x.op_str}" + (f"   ; fix {' '.join(f)}" if f else ""))
