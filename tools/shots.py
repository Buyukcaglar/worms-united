"""Development helper: the dumped frames (out/frames/*.bmp) as one contact sheet, out/sheet.png."""
import glob
import sys
from PIL import Image

fs = sorted(glob.glob('out/frames/*.bmp'), key=lambda f: int(f[f.rindex('_') + 1:-4]))
step = max(1, len(fs) // int(sys.argv[1]) if len(sys.argv) > 1 else 1)
fs = fs[::step]
cols = 4
ims = [Image.open(f).convert('RGB') for f in fs]
w, h = 320, 240
sheet = Image.new('RGB', (cols * w, ((len(ims) + cols - 1) // cols) * h))
for i, im in enumerate(ims):
    sheet.paste(im.resize((w, h)), ((i % cols) * w, (i // cols) * h))
sheet.save('out/sheet.png')
print(len(ims), 'frames:', ' '.join(f[f.rindex('_') + 1:-4] for f in fs))
