"""本書で使うモデル（取っ手の付いた壺と台座）を、glTF 2.0形式で作る。使い方: python tools/make_model.py（Pillowが必要）"""
import json
import math
import struct
from pathlib import Path

from PIL import Image, ImageDraw

ASSETS = Path(__file__).parent.parent / 'code' / 'assets'


def unit(v):
    length = math.sqrt(sum(c * c for c in v)) or 1.0
    return tuple(c / length for c in v)


def grid(columns, rows, point):
    """pointが返す(位置, 法線, uv)を格子に並べる。面は、外から見て反時計回り（glTFの決まり）。"""
    vertices = [point(c / columns, r / rows) for r in range(rows + 1) for c in range(columns + 1)]
    indices = []
    for r in range(rows):
        for c in range(columns):
            a = r * (columns + 1) + c
            b = a + columns + 1
            indices += [a, b, a + 1, a + 1, b, b + 1]
    return vertices, indices


def vase():
    """高さ0〜1.2の輪郭を、縦の軸の周りに1周させる。"""
    keys = [(0.0, 0.16), (0.04, 0.17), (0.30, 0.36), (0.62, 0.40), (0.88, 0.20), (1.04, 0.15), (1.20, 0.25)]

    def radius(y):
        for (y0, r0), (y1, r1) in zip(keys, keys[1:]):
            if y <= y1:
                t = (y - y0) / (y1 - y0)
                t = t * t * (3 - 2 * t)
                return r0 + (r1 - r0) * t
        return keys[-1][1]

    def point(u, v):
        y = 1.2 * (1 - v)
        angle = u * 2 * math.pi
        slope = (radius(min(y + 1e-3, 1.2)) - radius(max(y - 1e-3, 0.0))) / 2e-3
        r = radius(y)
        x, z = math.sin(angle), math.cos(angle)
        return (r * x, y, r * z), unit((x, -slope, z)), (u * 2, v)

    return grid(192, 128, point)


def handle():
    """円弧に沿った管。x+側へ張り出す。"""
    def point(u, v):
        along = -0.55 * math.pi + v * 1.1 * math.pi
        around = -u * 2 * math.pi
        center = (0.16 * math.cos(along), 0.22 * math.sin(along), 0.0)
        out = (math.cos(along), math.sin(along), 0.0)
        normal = tuple(o * math.cos(around) + s * math.sin(around) for o, s in zip(out, (0, 0, 1)))
        return tuple(c + n * 0.025 for c, n in zip(center, normal)), unit(normal), (u, v * 4)

    return grid(24, 64, point)


def box():
    vertices, indices = [], []
    for axis in range(3):
        for sign in (1, -1):
            normal = [0, 0, 0]
            normal[axis] = sign
            up = (0, 1, 0) if axis != 1 else (0, 0, -1)
            right = tuple(up[(i + 1) % 3] * normal[(i + 2) % 3] - up[(i + 2) % 3] * normal[(i + 1) % 3] for i in range(3))
            base = len(vertices)
            for x, y, uv in ((-1, 1, (0, 0)), (-1, -1, (0, 1)), (1, -1, (1, 1)), (1, 1, (1, 0))):
                vertices.append((tuple((n + r * x + u * y) / 2 for n, r, u in zip(normal, right, up)), tuple(normal), uv))
            indices += [base, base + 1, base + 2, base, base + 2, base + 3]
    return vertices, indices


def image():
    picture = Image.new('RGB', (1024, 1024), (228, 222, 206))
    draw = ImageDraw.Draw(picture)
    for y, color in ((90, (30, 60, 120)), (330, (30, 60, 120)), (640, (30, 60, 120)), (900, (30, 60, 120))):
        draw.rectangle((0, y, 1023, y + 24), fill=color)
        draw.rectangle((0, y + 34, 1023, y + 40), fill=color)
    for i in range(8):
        x = i * 128
        draw.polygon(((x + 64, 400), (x + 112, 500), (x + 64, 600), (x + 16, 500)), fill=(170, 48, 40))
        draw.polygon(((x + 64, 440), (x + 92, 500), (x + 64, 560), (x + 36, 500)), fill=(232, 190, 80))
        draw.arc((x + 4, 700, x + 124, 860), 180, 360, fill=(30, 60, 120), width=12)
        draw.ellipse((x + 52, 760, x + 76, 784), fill=(170, 48, 40))
        for k in range(4):
            draw.polygon(((x + k * 32, 320), (x + k * 32 + 16, 260), (x + k * 32 + 32, 320)), fill=(30, 60, 120))
    picture.save(ASSETS / 'vase.png')


def main():
    ASSETS.mkdir(parents=True, exist_ok=True)
    image()
    data = bytearray()
    views, accessors, meshes = [], [], []

    def add(content, target, component, kind, count, **extra):
        while len(data) % 4:
            data.append(0)
        views.append({'buffer': 0, 'byteOffset': len(data), 'byteLength': len(content), 'target': target})
        data.extend(content)
        accessors.append({'bufferView': len(views) - 1, 'componentType': component, 'count': count, 'type': kind, **extra})
        return len(accessors) - 1

    for name, (vertices, indices), material in (('Vase', vase(), 0), ('Handle', handle(), 1), ('Plinth', box(), 2)):
        positions = [v[0] for v in vertices]
        attributes = {
            'POSITION': add(b''.join(struct.pack('<3f', *p) for p in positions), 34962, 5126, 'VEC3', len(vertices),
                            min=[min(p[i] for p in positions) for i in range(3)],
                            max=[max(p[i] for p in positions) for i in range(3)]),
            'NORMAL': add(b''.join(struct.pack('<3f', *v[1]) for v in vertices), 34962, 5126, 'VEC3', len(vertices)),
            'TEXCOORD_0': add(b''.join(struct.pack('<2f', *v[2]) for v in vertices), 34962, 5126, 'VEC2', len(vertices)),
        }
        wide = len(vertices) > 65535
        index = add(struct.pack(f'<{len(indices)}{"I" if wide else "H"}', *indices), 34963, 5125 if wide else 5123,
                    'SCALAR', len(indices))
        meshes.append({'name': name, 'primitives': [{'attributes': attributes, 'indices': index, 'material': material}]})
        print(f'{name}: 頂点{len(vertices)} 三角形{len(indices) // 3}')

    document = {
        'asset': {'version': '2.0', 'generator': 'make_model.py'},
        'scene': 0,
        'scenes': [{'nodes': [0]}],
        'nodes': [
            {'name': 'Root', 'children': [1, 2, 3, 4]},
            {'name': 'Vase', 'mesh': 0, 'translation': [0, 0.5, 0]},
            {'name': 'Handle A', 'mesh': 1, 'translation': [0.30, 1.28, 0]},
            {'name': 'Handle B', 'mesh': 1, 'translation': [-0.30, 1.28, 0], 'rotation': [0, 1, 0, 0]},
            {'name': 'Plinth', 'mesh': 2, 'translation': [0, 0.25, 0], 'scale': [0.8, 0.5, 0.8]},
        ],
        'meshes': meshes,
        'materials': [
            {'name': 'Ceramic', 'pbrMetallicRoughness': {'baseColorTexture': {'index': 0}, 'metallicFactor': 0.0,
                                                         'roughnessFactor': 0.35}},
            {'name': 'Gold', 'pbrMetallicRoughness': {'baseColorFactor': [1.0, 0.77, 0.34, 1.0], 'metallicFactor': 1.0,
                                                      'roughnessFactor': 0.3}},
            {'name': 'Stone', 'pbrMetallicRoughness': {'baseColorFactor': [0.45, 0.43, 0.40, 1.0], 'metallicFactor': 0.0,
                                                       'roughnessFactor': 0.9}},
        ],
        'textures': [{'source': 0}],
        'images': [{'uri': 'vase.png'}],
        'buffers': [{'uri': 'vase.bin', 'byteLength': len(data)}],
        'bufferViews': views,
        'accessors': accessors,
    }
    (ASSETS / 'vase.bin').write_bytes(data)
    (ASSETS / 'vase.gltf').write_text(json.dumps(document, indent=1), encoding='utf-8')
    print('作成: vase.gltf, vase.bin, vase.png')


if __name__ == '__main__':
    main()
