"""Development helper: frames between two times (ms) as a 2-column sheet, out/sheet.png: big.py FROM TO [COUNT]"""
import glob
import sys
from PIL import Image

a, b = int(sys.argv[1]), int(sys.argv[2])
n = int(sys.argv[3]) if len(sys.argv) > 3 else 6
fs = [f for f in sorted(glob.glob('out/frames/*.bmp'), key=lambda f: int(f[f.rindex('_') + 1:-4])) if a <= int(f[f.rindex('_') + 1:-4]) <= b]
fs = fs[::max(1, len(fs) // n)][:n]
ims = [Image.open(f).convert('RGB').resize((640, 400)) for f in fs]
sheet = Image.new('RGB', (1280, 400 * ((len(ims) + 1) // 2)))
for i, im in enumerate(ims):
    sheet.paste(im, ((i % 2) * 640, (i // 2) * 400))
sheet.save('out/sheet.png')
print([f[f.rindex('_') + 1:-4] for f in fs])
