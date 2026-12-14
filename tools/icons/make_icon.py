# ne.ico を ne_source.png から作る(角を透明に丸め、32px 以下は猫の顔に寄せる)。
#   python make_icon.py ne_source.png ne.ico preview.png   (Pillow が要る。preview.png は大きさごとの確かめる絵)
import io, struct, sys
from PIL import Image, ImageDraw

src = Image.open(sys.argv[1]).convert('RGB')
W = src.size[0]
RADIUS = 230 / 1254   # 元の画像の角の丸み(辺に対する比)

def rounded(img, inset=0.004):
    """角を透明に(4倍で描いて縮めて縁を滑らかに。元の黒い縁が残らないよう少し内側)"""
    n = img.size[0]
    big = n * 4
    mask = Image.new('L', (big, big), 0)
    pad = big * inset
    ImageDraw.Draw(mask).rounded_rectangle((pad, pad, big - 1 - pad, big - 1 - pad), radius=big * RADIUS, fill=255)
    out = img.convert('RGBA')
    out.putalpha(mask.resize((n, n), Image.LANCZOS))
    return out

full = rounded(src)
# 小さいもの: 輪と箱は潰れるので、猫の顔に寄せる(背景の紺はそのまま、角を丸め直す)
face_box = (180, 160, 1080, 1060)   # 小さいものに使う所(元の画像の座標。猫の顔と、輪の一部)
face = rounded(src.crop(face_box).resize((W, W), Image.LANCZOS))

images = {}
for size in (16, 20, 24, 32, 40, 48, 64, 256):
    base = face if size <= 32 else full
    small = base.resize((size, size), Image.LANCZOS)
    r, g, b, a = small.split()
    small.putalpha(a.point(lambda v: 0 if v < 8 else v))   # 縮めた縁のごく薄い所は透明に(角を確実に抜く)
    images[size] = small

# ICO: 256 は PNG、ほかは 32 ビットの BMP(古い道具でも読めるように。AND マスクは透明の所を 1)
def bmp_entry(img):
    n = img.size[0]
    info = struct.pack('<IiiHHIIiiII', 40, n, n * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    rows = b''
    for y in range(n - 1, -1, -1):   # 下の行から
        for x in range(n):
            r, g, b_, a_ = img.getpixel((x, y))
            rows += bytes((b_, g, r, a_))
    stride = ((n + 31) // 32) * 4
    mask = b''
    for y in range(n - 1, -1, -1):
        bits = bytearray(stride)
        for x in range(n):
            if img.getpixel((x, y))[3] == 0:
                bits[x // 8] |= 0x80 >> (x % 8)
        mask += bytes(bits)
    return info + rows + mask

entries = []
for size in sorted(images):
    if size >= 256:
        buf = io.BytesIO(); images[size].save(buf, 'PNG', optimize=True); entries.append((size, buf.getvalue()))
    else:
        entries.append((size, bmp_entry(images[size])))
header = struct.pack('<HHH', 0, 1, len(entries))
offset = 6 + 16 * len(entries)
dir_bytes = b''; data = b''
for size, payload in entries:
    dir_bytes += struct.pack('<BBBBHHII', size % 256, size % 256, 0, 0, 1, 32, len(payload), offset + len(data))
    data += payload
open(sys.argv[2], 'wb').write(header + dir_bytes + data)

# 確かめる絵: 各大きさを並べる(実寸と 8 倍)
sheet = Image.new('RGBA', (1400, 560), (40, 40, 40, 255))
x = 10
for size in sorted(images):
    sheet.alpha_composite(images[size], (x, 10))
    if size <= 64:
        big = images[size].resize((size * 4, size * 4), Image.NEAREST)
        sheet.alpha_composite(big, (x, 290))
    x += max(size, size * 4 if size <= 64 else 0) + 12 if size <= 64 else size + 12
sheet.save(sys.argv[3])
