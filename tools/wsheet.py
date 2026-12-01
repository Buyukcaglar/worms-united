"""Development helper: the last dumped frames (out/frames/*.bmp) at their own shape, doubled, as out/wide.png.
   python tools/wsheet.py [COUNT] [FROM_MS]"""
import glob
import sys
from PIL import Image

n = int(sys.argv[1]) if len(sys.argv) > 1 else 6
t0 = int(sys.argv[2]) if len(sys.argv) > 2 else 0
fs = sorted(glob.glob('out/frames/*.bmp'), key=lambda f: int(f[f.rindex('_') + 1:-4]))
fs = [f for f in fs if int(f[f.rindex('_') + 1:-4]) >= t0]
step = max(1, len(fs) // n)
fs = fs[::step][:n]
ims = [Image.open(f).convert('RGB') for f in fs]
W = max(i.size[0] for i in ims) * 2
sheet = Image.new('RGB', (W * 2, 400 * ((len(ims) + 1) // 2)), (40, 0, 40))
for k, im in enumerate(ims):
    sheet.paste(im.resize((im.size[0] * 2, 400), Image.NEAREST), ((k % 2) * W, (k // 2) * 400))
sheet.save('out/wide.png')
print(' '.join(f[f.rindex('_') + 1:-4] + ':%dx%d' % i.size for f, i in zip(fs, [Image.open(f) for f in fs])))
