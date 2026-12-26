"""本書で使う画像を作る。使い方: python tools/make_textures.py（Pillowが必要）"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ASSETS = Path(__file__).parent.parent / 'code' / 'assets'


def crate():
    """512×512の木箱。左上に「上」の印を付け、向きの間違いに気づけるようにする。"""
    image = Image.new('RGB', (512, 512), (150, 105, 60))
    draw = ImageDraw.Draw(image)
    for i in range(8):
        shade = (i * 37) % 23 - 11
        draw.rectangle((0, i * 64, 511, i * 64 + 61), fill=(158 + shade, 112 + shade, 66 + shade))
        for k in range(5):
            y = i * 64 + 8 + k * 11
            draw.line((0, y, 511, y + (i + k) % 5 - 2), fill=(138 + shade, 95 + shade, 53 + shade), width=2)
    for box in ((0, 0, 511, 55), (0, 456, 511, 511), (0, 0, 55, 511), (456, 0, 511, 511)):
        draw.rectangle(box, fill=(116, 78, 42), outline=(74, 47, 24), width=4)
    for x, y in ((28, 28), (484, 28), (28, 484), (484, 484)):
        draw.ellipse((x - 10, y - 10, x + 10, y + 10), fill=(190, 190, 195), outline=(70, 70, 75), width=2)
    draw.polygon(((256, 120), (336, 230), (286, 230), (286, 380), (226, 380), (226, 230), (176, 230)), fill=(60, 38, 20))
    image.save(ASSETS / 'crate.png')


def floor():
    """500×500の床。幅が2のべき乗ではないので、行の間隔の間違いに気づける。"""
    image = Image.new('RGB', (500, 500))
    draw = ImageDraw.Draw(image)
    for row in range(10):
        for column in range(10):
            light = (row + column) % 2 == 0
            color = (214, 210, 200) if light else (72, 78, 92)
            draw.rectangle((column * 50, row * 50, column * 50 + 49, row * 50 + 49), fill=color)
    font = ImageFont.load_default(28)
    for row in range(10):
        draw.text((8, row * 50 + 8), str(row), fill=(200, 70, 50), font=font)
    image.save(ASSETS / 'floor.png')


if __name__ == '__main__':
    ASSETS.mkdir(parents=True, exist_ok=True)
    crate()
    floor()
    print('作成:', ', '.join(p.name for p in sorted(ASSETS.glob('*.png'))))
