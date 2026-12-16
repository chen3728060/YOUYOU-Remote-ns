"""Recover original local APK menu artwork; generated pixels stay in .tools."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import struct
import sys
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / '.tools/image-libs'))
from PIL import Image, ImageDraw, ImageOps
import resvg_py
from resource_manifest import PRIVATE_UI, UI_SIZES

SOURCES = {
    'account': 'ic_placeholder_avatar',
    'arrow': 'ic_arrow_right_white_20',
    'attachment': 'ic_toolbar_attachment_24',
    'back': 'ic_tv_toolbar_back',
    'device': 'ic_toolbar_desktop_24',
    'display': 'ic_toolbar_display_24',
    'exit': 'ic_toolbar_exit_remote_24',
    'fps': 'ic_tv_toolbar_frame_rate',
    'gamepad': 'ic_tv_gamepad',
    'guide': 'ic_toolbar_gesture_guide',
    'keyboard': 'ic_toolbar_keyboard_24',
    'more': 'ic_toolbar_more_24',
    'picture': 'ic_tv_toolbar_picture',
    'radio': 'ic_toolbar_radio_circle_selected_16',
    'radio_empty': 'ic_toolbar_radio_circle_normal_16',
    'refresh': 'ic_refresh_20',
    'safety': 'ic_toolbar_safety_24',
    'sound': 'ic_toolbar_audio_on_24',
    'windows': 'ic_toolbar_windows_24',
}


def decode_xml(data):
    if data.lstrip().startswith(b'<'):
        root = ET.fromstring(data)
        for node in root.iter():
            node.attrib = {k.rsplit('}', 1)[-1]: v for k, v in node.attrib.items()}
        return root
    if len(data) < 8 or struct.unpack_from('<H', data)[0] != 3:
        raise ValueError('Not an Android XML resource')
    strings, stack, root = [], [], None
    pos = 8
    while pos < len(data):
        kind, header, size = struct.unpack_from('<HHI', data, pos)
        if header < 8 or size < header or pos + size > len(data):
            raise ValueError('Invalid Android XML chunk')
        if kind == 1:
            count, _, flags, start, _ = struct.unpack_from('<5I', data, pos + 8)
            offsets = struct.unpack_from('<' + str(count) + 'I', data, pos + header)
            for offset in offsets:
                at = pos + start + offset
                if flags & 0x100:
                    def length(at):
                        value = data[at]
                        if value & 128:
                            return ((value & 127) << 8) | data[at + 1], at + 2
                        return value, at + 1
                    _, at = length(at)
                    n, at = length(at)
                    strings.append(data[at:at + n].decode('utf-8'))
                else:
                    n = struct.unpack_from('<H', data, at)[0]
                    at += 2
                    if n & 0x8000:
                        n = ((n & 0x7fff) << 16) | struct.unpack_from('<H', data, at)[0]
                        at += 2
                    strings.append(data[at:at + n * 2].decode('utf-16le'))
        elif kind == 0x102:
            _, name, start, stride, count = struct.unpack_from('<IIHHH', data, pos + 16)
            attrs = {}
            for index in range(count):
                at = pos + 16 + start + index * stride
                _, key, raw = struct.unpack_from('<III', data, at)
                value = struct.unpack_from('<I', data, at + 16)[0]
                value_type = data[at + 15]
                if raw != 0xffffffff:
                    value = strings[raw]
                elif value_type == 3:
                    value = strings[value]
                elif value_type == 4:
                    value = struct.unpack('<f', struct.pack('<I', value))[0]
                elif value_type in (1, 2):
                    value = '@' + hex(value)
                attrs[strings[key]] = value
            node = ET.Element(strings[name], attrs)
            if stack:
                stack[-1].append(node)
            else:
                root = node
            stack.append(node)
        elif kind == 0x103:
            stack.pop()
        pos += size
    if root is None or stack:
        raise ValueError('Incomplete Android XML tree')
    return root


def color(value):
    if isinstance(value, str):
        if not value.startswith('#'):
            raise ValueError('Unresolved vector color: ' + value)
        text = value[1:]
        if len(text) in (3, 4):
            text = ''.join(c * 2 for c in text)
        if len(text) == 6:
            text = 'ff' + text
        value = int(text, 16)
    return f'#{value & 0xffffff:06x}', ((value >> 24) & 255) / 255


def vector_svg(node):
    if node.tag != 'vector':
        raise ValueError('Expected VectorDrawable')
    svg = ET.Element('svg', xmlns='http://www.w3.org/2000/svg',
                     viewBox=f"0 0 {node.attrib['viewportWidth']} {node.attrib['viewportHeight']}")
    for path in node:
        # The mapped menu vectors contain paths only; reject unsupported art.
        if path.tag != 'path' or any(k.startswith('trimPath') for k in path.attrib):
            raise ValueError('Unsupported VectorDrawable element')
        attrs = path.attrib
        target = ET.SubElement(svg, 'path', d=str(attrs['pathData']))
        for source, dest in [('fillColor', 'fill'), ('strokeColor', 'stroke')]:
            rgb, alpha = color(attrs.get(source, 0xff000000 if dest == 'fill' else 0))
            target.set(dest, rgb)
            target.set(dest + '-opacity', str(alpha * float(attrs.get(dest + 'Alpha', 1))))
        for source, dest in [('strokeWidth', 'stroke-width'), ('strokeMiterLimit', 'stroke-miterlimit')]:
            if source in attrs:
                target.set(dest, str(attrs[source]))
        for source, dest, choices in [('strokeLineCap', 'stroke-linecap', ['butt', 'round', 'square']),
                                      ('strokeLineJoin', 'stroke-linejoin', ['miter', 'round', 'bevel'])]:
            if source in attrs:
                value = attrs[source]
                target.set(dest, choices[value] if isinstance(value, int) else value)
        fill_rule = attrs.get('fillType', 0)
        target.set('fill-rule', 'evenodd' if fill_rule in (1, 'evenOdd') else 'nonzero')
    return ET.tostring(svg, encoding='unicode')


def source_image(apk, name):
    candidates = [p for p in apk.namelist() if p.startswith('res/drawable') and
                  p.rsplit('/', 1)[-1] in (name + '.png', name + '.xml') and 'night' not in p]
    pngs = [p for p in candidates if p.endswith('.png')]
    if pngs:
        path = max(pngs, key=lambda p: Image.open(io.BytesIO(apk.read(p))).width *
                   Image.open(io.BytesIO(apk.read(p))).height)
        data = apk.read(path)
        return path, data, Image.open(io.BytesIO(data)).convert('RGBA')
    if not candidates:
        raise ValueError('Missing original drawable: ' + name)
    path = sorted(candidates, key=lambda p: (not p.startswith('res/drawable/'), p))[0]
    data = apk.read(path)
    svg = vector_svg(decode_xml(data))
    rendered = resvg_py.svg_to_bytes(svg_string=svg, width=256, height=256)
    return path, data, Image.open(io.BytesIO(rendered)).convert('RGBA')


def fit(image, size):
    image = ImageOps.contain(image, size, Image.Resampling.LANCZOS)
    result = Image.new('RGBA', size)
    result.alpha_composite(image, ((size[0] - image.width) // 2, (size[1] - image.height) // 2))
    if result.getchannel('A').getbbox() is None:
        raise ValueError('Original icon rendered fully transparent')
    return result


def extract(apk_path, output):
    if {name + '.rgba' for name in SOURCES} != set(PRIVATE_UI):
        raise ValueError('Original icon mapping does not match FULL resource list')
    output.mkdir(parents=True, exist_ok=True)
    preview = Image.new('RGB', (1200, 900), (30, 30, 33))
    draw = ImageDraw.Draw(preview)
    records = {}
    with zipfile.ZipFile(apk_path) as apk:
        for index, (name, drawable) in enumerate(SOURCES.items()):
            path, original, image = source_image(apk, drawable)
            size = UI_SIZES[name + '.rgba']
            packed = fit(image, size)
            data = packed.tobytes()
            (output / (name + '.rgba')).write_bytes(data)
            records[name + '.rgba'] = {'apk_path': path, 'source_sha256': hashlib.sha256(original).hexdigest(),
                                     'width': size[0], 'height': size[1], 'sha256': hashlib.sha256(data).hexdigest()}
            x, y = index % 4 * 300, index // 4 * 180
            draw.text((x + 12, y + 10), name, fill='white')
            draw.text((x + 12, y + 34), 'APK', fill=(176, 179, 184))
            draw.text((x + 160, y + 34), 'PACKED', fill=(176, 179, 184))
            for dx, tile in [(12, fit(image, (124, 108))),
                             (160, fit(Image.frombytes('RGBA', size, data), (124, 108)))]:
                preview.paste(tile, (x + dx, y + 59), tile)
    preview.save(output / 'icon-preview.png')
    (output / 'source-manifest.json').write_text(json.dumps(records, indent=2) + '\n', encoding='utf-8')
    return records


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('apk', type=Path)
    parser.add_argument('--output', type=Path, default=ROOT / '.tools/ui-tv')
    args = parser.parse_args()
    records = extract(args.apk, args.output)
    print(f'Restored {len(records)} original menu assets in {args.output}')
