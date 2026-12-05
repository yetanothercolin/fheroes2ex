#!/usr/bin/env python3
"""Validate and embed the fork artwork listed in the three image manifests."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import zlib

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / 'files/images/artifacts'
SPELLS = ROOT / 'files/images/spells'
SKILLS = ROOT / 'files/images/skills'
OUTPUT = ROOT / 'src/fheroes2/resource/artifact_art_data.h'


def paeth(a, b, c):
    p = a + b - c
    da, db, dc = abs(p - a), abs(p - b), abs(p - c)
    return a if da <= db and da <= dc else b if db <= dc else c


def read_png(path):
    source = path.read_bytes()
    if source[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError(f'Not a PNG: {path}')
    offset = 8
    compressed = bytearray()
    width = height = channels = 0
    while offset < len(source):
        length, = struct.unpack_from('>I', source, offset)
        kind = source[offset + 4:offset + 8]
        payload = source[offset + 8:offset + 8 + length]
        checksum, = struct.unpack_from('>I', source, offset + 8 + length)
        if zlib.crc32(kind + payload) & 0xffffffff != checksum:
            raise ValueError(f'PNG checksum mismatch: {path}')
        offset += length + 12
        if kind == b'IHDR':
            width, height, depth, color, compression, filtering, interlace = struct.unpack('>IIBBBBB', payload)
            if depth != 8 or color not in (2, 6) or compression or filtering or interlace:
                raise ValueError(f'Expected non-interlaced 8-bit RGB/RGBA PNG: {path}')
            if not 0 < width <= 4096 or not 0 < height <= 4096:
                raise ValueError(f'Invalid dimensions: {path}')
            channels = 3 if color == 2 else 4
        elif kind == b'IDAT':
            compressed.extend(payload)
        elif kind == b'IEND':
            break
    if not channels:
        raise ValueError(f'Missing PNG header: {path}')
    decoded = zlib.decompress(compressed)
    stride = width * channels
    if len(decoded) != height * (stride + 1):
        raise ValueError(f'Invalid PNG pixel length: {path}')
    previous = bytearray(stride)
    rgba = bytearray()
    for y in range(height):
        row_start = y * (stride + 1)
        method = decoded[row_start]
        if method > 4:
            raise ValueError(f'Unknown PNG filter: {path}')
        row = bytearray(decoded[row_start + 1:row_start + stride + 1])
        for i in range(stride):
            left = row[i - channels] if i >= channels else 0
            up = previous[i]
            upper_left = previous[i - channels] if i >= channels else 0
            predictor = (0, left, up, (left + up) // 2, paeth(left, up, upper_left))[method]
            row[i] = (row[i] + predictor) & 255
        if channels == 4:
            rgba.extend(row)
        else:
            for i in range(0, stride, 3):
                rgba.extend(row[i:i + 3])
                rgba.append(255)
        previous = row
    return width, height, bytes(rgba)


def pack():
    digest = hashlib.sha256()
    arrays = []

    def entries(directory, section):
        manifest_path = directory / 'manifest.json'
        content = manifest_path.read_bytes()
        digest.update(content)
        seen = set()
        for entry in json.loads(content)[section]:
            ident = entry['id']
            if ident in seen or not re.fullmatch(r'[A-Z][A-Z0-9_]*', ident):
                raise ValueError(f'Invalid or duplicate ID {ident} in {manifest_path}')
            seen.add(ident)
            yield entry, ident

    def embed(path, name, size, *, opaque=False, shadow=False):
        width, height, pixels = read_png(path)
        if (width, height) != size:
            raise ValueError(f'Expected {size[0]}×{size[1]} artwork: {path}')
        alpha = pixels[3::4]
        if opaque:
            if any(value != 255 for value in alpha):
                raise ValueError(f'Expected an opaque portrait: {path}')
        else:
            if 255 not in alpha or 0 not in alpha:
                raise ValueError(f'Expected a visible subject and transparent padding: {path}')
            for index, value in enumerate(alpha):
                if value not in (0, 255) and not (shadow and pixels[index * 4:index * 4 + 3] == b'\0\0\0'):
                    raise ValueError(f'Unexpected partially transparent color: {path}')
                x, y = index % width, index // width
                if value == 255 and (x in (0, width - 1) or y in (0, height - 1)):
                    raise ValueError(f'Artwork needs a transparent margin around the subject: {path}')
        digest.update(path.read_bytes())
        compressed = zlib.compress(pixels, 9)
        rows = ['    ' + ', '.join(f'0x{n:02x}' for n in compressed[i:i+20]) + ',' for i in range(0, len(compressed), 20)]
        arrays.append(f'inline constexpr uint8_t {name}[] = {{\n' + '\n'.join(rows) + '\n};\n')
        return f'{{ {name}, sizeof( {name} ), {width}, {height} }}'

    records = []
    for entry, ident in entries(ART, 'artifacts'):
        portrait = embed(ART / entry['portrait'], f'{ident.lower()}_portrait', (64, 64), opaque=True)
        sprite = embed(ART / entry['adventure_map_file'], f'{ident.lower()}_map', (32, 32), shadow=True)
        records.append(f'    {{ Artifact::{ident}, {portrait}, {sprite} }},')

    spell_records = []
    for entry, ident in entries(SPELLS, 'spells'):
        # The renderer adds a one-pixel outline, bringing the book icon to 48×44.
        icon = embed(SPELLS / entry['file'], f'{ident.lower()}_spell', (46, 42))
        spell_records.append(f'    {{ Spell::{ident}, {icon} }},')

    indicator_records = []
    for entry, ident in entries(SPELLS, 'indicators'):
        icon = embed(SPELLS / entry['file'], f'{ident.lower()}_indicator', (32, 32))
        indicator_records.append(f'    {{ SpellIndicator::{ident}, {icon} }},')

    skill_records = []
    for entry, ident in entries(SKILLS, 'skills'):
        large = embed(SKILLS / entry['large'], f'{ident.lower()}_skill_large', (64, 40))
        compact = embed(SKILLS / entry['compact'], f'{ident.lower()}_skill_compact', (32, 32))
        skill_records.append(f'    {{ Skill::Secondary::{ident}, {large}, {compact} }},')

    return f'''// Generated by script/assets/pack_artifact_art.py. Do not edit.
// Source SHA-256: {digest.hexdigest()}
// Lossless RGBA source data; palette conversion happens in the engine.
#pragma once

#include <cstddef>
#include <cstdint>
#include "artifact.h"
#include "artifact_art.h"
#include "spell.h"
#include "skill.h"

namespace fheroes2ex::art_data
{{
struct Image
{{
    const uint8_t * data;
    size_t size;
    int width, height;
}};
struct ArtifactImages
{{
    int id;
    Image portrait, map;
}};
struct SpellImage
{{
    int id;
    Image icon;
}};
struct SkillImage
{{
    int id;
    Image large, compact;
}};
struct IndicatorImage
{{
    SpellIndicator id;
    Image icon;
}};

''' + '\n'.join(arrays) + '\ninline constexpr ArtifactImages images[] = {\n' + '\n'.join(records) + '\n};\ninline constexpr SpellImage spells[] = {\n' + '\n'.join(spell_records) + '\n};\ninline constexpr IndicatorImage indicators[] = {\n' + '\n'.join(indicator_records) + '\n};\ninline constexpr SkillImage skills[] = {\n' + '\n'.join(skill_records) + '\n};\n}\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true', help='Fail if embedded artwork does not match source PNGs')
    args = parser.parse_args()
    generated = pack()
    if args.check:
        if not OUTPUT.is_file() or OUTPUT.read_text() != generated:
            parser.exit(1, 'Embedded artwork is stale; run script/assets/pack_artifact_art.py\n')
        print('Embedded artwork matches all three image manifests.')
    else:
        if not OUTPUT.is_file() or OUTPUT.read_text() != generated:
            OUTPUT.write_text(generated)
        else:
            OUTPUT.touch()
        print(f'Packed artwork into {OUTPUT.relative_to(ROOT)}')


if __name__ == '__main__':
    main()
