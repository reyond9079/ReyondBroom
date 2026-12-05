#!/usr/bin/env python3
"""Check actual viewport pixels for translucent brush contact and clearance."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from PIL import Image, ImageChops


def brush(lo, hi, material):
    x, y, z = lo
    X, Y, Z = hi
    planes = (
        ((x, Y, Z), (x, y, Z), (x, y, z)),
        ((X, y, z), (X, y, Z), (X, Y, Z)),
        ((X, y, Z), (X, y, z), (x, y, z)),
        ((x, Y, z), (X, Y, z), (X, Y, Z)),
        ((X, Y, z), (x, Y, z), (x, y, z)),
        ((x, y, Z), (x, Y, Z), (X, Y, Z)),
    )
    return '{\n' + ''.join(' '.join('( %d %d %d )' % point for point in plane)
                           + f' {material} 0 0 0 1 1\n' for plane in planes) + '}\n'


def make_fixture(data):
    # Mismatched perimeters put the two shared planes on different triangles.
    # The camera is inside the translucent volume and faces the opaque wall.
    wall = brush((0, -768, -512), (96, 768, 512), 'ftebroom/qa_green')
    header = '// ReyondBroom profile=quake3 format=quake3\n'
    solid = header + '{\n"classname" "worldspawn"\n' + wall
    # Supply the same fields the editor exports after indexing game materials.
    (data / 'ftebroom-material-tags.txt').write_text(
        '"contactqa/glass" 64 "textures/ftebroom/qa_red.tga" .45 0 "blend" "" 0\n'
        '"*water" 32 "textures/ftebroom/qa_blue.tga" 1 0 "" "" 0\n')
    (data / 'maps/contact-solid.map').write_text(solid + '}\n')
    for label, material in [('trigger', 'ftebroom/qa_red'), ('glass', 'contactqa/glass'), ('water', '*water')]:
        for gap in (0, 20):
            volume = brush((-256, -256, -384), (-gap, 304, 288), material)
            if label == 'trigger':
                scene = solid + '}\n{\n"classname" "trigger_multiple"\n' + volume + '}\n'
            else:
                scene = solid + volume + '}\n'
            (data / f'maps/contact-{label}-{gap}.map').write_text(scene)


def render(runtime, output, engine_override, qc_override, baseline):
    data = runtime / 'ftebroom'
    engine = runtime / ('bin/fteqw64.exe' if os.name == 'nt' else 'fteqw-gl64')
    if engine_override:
        shutil.copy2(engine_override, engine)
        engine.chmod(engine.stat().st_mode | 0o111)
    if qc_override:
        shutil.copyfile(qc_override, data / 'csaddon.dat')
    make_fixture(data)
    # Keep the planes in both the regular and QuakeC fallback draw paths.
    cfg = ['exec ftebroom.cfg', 'set ftebroom_skip_setup 1', 'set ftebroom_view_layout 1',
           'set ftebroom_grid_visible 0', 'set ftebroom_show_edges 0',
           'set ftebroom_shade_faces 0', 'set ftebroom_show_entity_names 0',
           'set ftebroom_show_entity_bounds 0', 'set ftebroom_show_brush_entity_bounds 0',
           'set ftebroom_tool_opacity .45']
    cases = []
    time = 12.0
    for mode, native, flat in [('native', 1, 0), ('fallback', 0, 0), ('flat', 1, 1)]:
        cfg.extend((f'in {time} set ftebroom_native_faces {native}',
                    f'in {time} set ftebroom_render_faces {flat}'))
        for fixture in ('solid', 'trigger-0', 'trigger-20', 'glass-0', 'glass-20', 'water-0', 'water-20'):
            if flat and fixture not in ('solid', 'trigger-0'):
                continue
            cfg.append(f'in {time+.2:.1f} mapedit maps/contact-{fixture}.map')
            time += 2.0
            for setting in ('ftebroom_grid_visible 0', 'ftebroom_grid_plane 0', 'ftebroom_show_edges 0',
                            'ftebroom_show_brush_entity_bounds 0', 'ftebroom_tool_opacity .45',
                            'ftebroom_quake1 1', 'r_wateralpha .45', 'ftebroom_material_tag_epoch 701'):
                cfg.append(f'in {time-.3:.1f} set {setting}')
            for angle in (0, 33):
                name = f'{mode}-{fixture}-{angle}'
                cfg.append(f'in {time:.1f} ftebroom_camera_restore -100 0 24 -9 {angle} 0 70')
                cfg.append(f'in {time+.3:.1f} screenshot {name}.png')
                cases.append((mode, fixture, angle, name))
                time += .7
    cfg.append(f'in {time+1:.1f} quit force')
    (data / 'contact-qa.cfg').write_text('\n'.join(cfg) + '\n')
    with (output / 'engine.log').open('wb') as log:
        subprocess.run([str(engine), '-nohome', '-noupdates', '-nosound', '-condebug',
                        '-window', '-width', '1024', '-height', '768', '-basedir', str(runtime),
                        '+set', 'ftebroom_skip_setup', '1', '+exec', 'contact-qa.cfg'],
                       cwd=runtime, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=time+20)
    for name in ('qconsole.log', 'ftebroom-material-tags.txt'):
        if (data / name).exists():
            shutil.copyfile(data / name, output / name)
    failures = []
    for mode, fixture, angle, name in cases:
        matches = list(data.rglob(name + '.png'))
        assert len(matches) == 1, f'Missing screenshot {name}'
        shutil.copyfile(matches[0], output / (name+'.png'))
        if fixture == 'solid':
            continue
        with Image.open(output / (name+'.png')) as shot, Image.open(
                output / f'{mode}-solid-{angle}.png') as ref:
            assert shot.size == (1024,768)
            # The 3D view is on the left of the inspector at this size.
            comparison = (128, 370, 360, 530)
            lhs = shot.convert('RGB').crop(comparison)
            rhs = ref.convert('RGB').crop(comparison)
            difference = ImageChops.difference(lhs, rhs)
            changed = difference.convert('L').point(lambda value: value > 5).histogram()[1]
            print(f'{name} {changed} differing pixels', flush=True)
            if baseline:
                continue
            if fixture.endswith('-0') and changed:
                failures.append(f'Translucent contact leaks through the opaque wall in {name}')
            elif fixture.endswith('-20') and changed <= lhs.width*lhs.height*.8:
                failures.append(f'Translucent surface disappeared with clearance in {name}')
    assert not failures, '\n'.join(failures)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('runtime', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--engine', type=Path)
    parser.add_argument('--qc', type=Path)
    parser.add_argument('--baseline', action='store_true')
    args = parser.parse_args()
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='reyond-contact-') as temp:
        runtime = Path(temp) / 'editor'
        shutil.copytree(args.runtime, runtime)
        render(runtime, args.output, args.engine, args.qc, args.baseline)


if __name__ == '__main__':
    main()
