#!/usr/bin/env python3
"""Render the authored daylight frames and the desktop's schedule table."""
import argparse
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def schedule_header(manifest):
    frames = {frame['name']: index for index, frame in enumerate(manifest['frames'])}
    schedule = manifest['schedule']
    if (len(frames) != len(manifest['frames']) or schedule[0][0] != 0 or schedule[-1][0] != 1440
            or schedule[0][1] != schedule[-1][1]
            or any(a[0] >= b[0] or a[0] % 5 for a, b in zip(schedule, schedule[1:]))):
        raise ValueError('invalid daylight schedule')
    rows = ''.join(f'    {{{minute},{frames[name]}}},\n' for minute, name in schedule)
    return ('/* Generated from tools/daylight_wallpapers.json. */\n'
            '#ifndef SRVROS_WALLPAPER_DAYLIGHT_DATA_H\n#define SRVROS_WALLPAPER_DAYLIGHT_DATA_H\n'
            f'enum {{ DESK_DAYLIGHT_FRAME_COUNT={len(frames)},'
            f' DESK_DAYLIGHT_WIDTH={manifest["width"]}, DESK_DAYLIGHT_HEIGHT={manifest["height"]} }};\n'
            'static const struct desk_daylight_anchor { unsigned minute,frame; } desk_daylight_anchors[]={\n'
            f'{rows}}};\n#endif\n')


def render(manifest, generator, output):
    size = f'{manifest["width"]}x{manifest["height"]}'
    cli = generator.resolve() / 'cli.js'
    for style in manifest['styles']:
        base = ['node', str(cli), '--size', size, '--format', 'png']
        for field in ('seed', 'density', 'relief'):
            base.extend((f'--{field}', str(style[field])))
        for index, frame in enumerate(manifest['frames']):
            direction = (style['direction'] + frame['direction_offset']) % 360
            contrast = style['contrast'] * frame['contrast_scale']
            target = output / f'{style["id"]}-{index}.png'
            color = style['palette'][frame['name']]
            subprocess.run(base + ['--color', color, '--direction', str(direction), '--contrast', f'{contrast:.4f}',
                           '--elevation', str(frame['elevation']), '--exposure', str(frame['exposure']),
                           f'--warmth={frame["warmth"]}', '--output', str(target), '--force'], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('generator', nargs='?', type=Path, help='Path to the geom_gen checkout')
    parser.add_argument('--output', type=Path, default=ROOT / 'assets/wallpapers/daylight')
    parser.add_argument('--header', type=Path, default=ROOT / 'shared/include/srvros/wallpaper_daylight_data.h')
    parser.add_argument('--check', action='store_true', help='Verify the schedule header without generating images')
    args = parser.parse_args()
    manifest = json.loads(Path(__file__).with_name('daylight_wallpapers.json').read_text())
    phases = {frame['name'] for frame in manifest['frames']}
    for style in manifest['styles']:
        palette = style.get('palette')
        if (not isinstance(palette, dict) or palette.keys() != phases
                or any(not isinstance(color, str) or not re.fullmatch(r'#[0-9a-fA-F]{6}', color)
                       for color in palette.values())):
            parser.error(f'{style["name"]} must specify one hex color per Daylight phase')
    header = schedule_header(manifest)
    if args.check:
        if args.header.read_text() != header:
            parser.error('the Daylight schedule header is out of date')
        return
    if not args.generator:
        parser.error('a geom_gen checkout is required to render the Daylight wallpapers')
    render(manifest, args.generator, args.output)
    args.header.write_text(header)


if __name__ == '__main__':
    main()
