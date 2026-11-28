"""Rebuild a native editor distribution from a verified compatible base runtime.

Plugins/game compilers stay pinned to the base distribution. A rebuilt engine
and its sources can be supplied for each platform. Current CSQC is rebuilt. Windows
must supply the rebuilt audio helper used by the current multitrack editor.
"""
from pathlib import Path
import argparse
import hashlib
import io
import json
import re
import runpy
import shutil
import subprocess
import tarfile
import zipfile

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--platform', choices=['Windows-x64', 'Linux-x64', 'Linux-SDL2-x64'], required=True)
p.add_argument('--base-runtime', type=Path, required=True)
p.add_argument('--base-sources', type=Path, required=True)
p.add_argument('--module', type=Path, required=True)
p.add_argument('--engine', type=Path)
p.add_argument('--engine-source', type=Path)
p.add_argument('--imgui-source', type=Path)
p.add_argument('--audio-dir', type=Path)
p.add_argument('--texture-cli', type=Path)
p.add_argument('--sound-cli', type=Path)
p.add_argument('--csprogs', type=Path, required=True)
p.add_argument('--version', required=True)
p.add_argument('--output', type=Path, required=True)
p.add_argument('--test-only', action='store_true')
a = p.parse_args()
windows = a.platform == 'Windows-x64'
if bool(a.engine) != bool(a.engine_source):
    p.error('Supply --engine and --engine-source together')
if windows and (not a.audio_dir or not (a.audio_dir / 'ffmpeg.exe').is_file()):
    p.error('Windows requires the rebuilt audio helper and corresponding sources')
src = Path(__file__).resolve().parents[1]
out = a.output.resolve()
out.mkdir(parents=True, exist_ok=False)
if windows:
    with zipfile.ZipFile(a.base_runtime) as archive:
        archive.extractall(out)
else:
    with tarfile.open(a.base_runtime) as archive:
        archive.extractall(out, filter='data')
root = out / ('ReyondBroom-Windows-x64' if windows else 'ReyondBroom-Linux-x64')
if a.platform == 'Linux-SDL2-x64' and not a.engine and not (root/'linux-sdl2-build').is_file():
    p.error('Reusing an SDL2 engine requires an SDL2 base archive')

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

manifest = json.loads((root / 'distribution-manifest.json').read_text())
actual = {f.relative_to(root).as_posix() for f in root.rglob('*') if f.is_file()}
assert actual == set(manifest) | {'distribution-manifest.json'}, 'Unexpected base files'
for name, digest in manifest.items():
    assert sha(root / name) == digest, name
sources = out / 'corresponding-sources'
with zipfile.ZipFile(a.base_sources) as archive:
    archive.extractall(sources)
runpy.run_path(str(src/'scripts/fetch-ericw.py'))['install'](
    root/'tools/ericw', a.platform, sources/'tools/ericw')
if windows:
    for name in ('msvcp140.dll','vcruntime140.dll','vcruntime140_1.dll'):
        assert (root/'tools/ericw'/name).is_file(), 'Missing portable compiler runtime: '+name
if a.imgui_source:
    tracked = subprocess.check_output(['git', 'ls-files', '-z'], cwd=a.imgui_source).decode().split('\0')
    with zipfile.ZipFile(sources / 'sources/imgui-source.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
        for name in sorted(tracked):
            if name and (a.imgui_source / name).is_file():
                archive.write(a.imgui_source / name, name)
shutil.rmtree(sources / 'sources/ftebroom')
(sources / 'sources/ftebroom').mkdir()
checkout = subprocess.check_output(['git', 'archive', 'HEAD'], cwd=src)
with tarfile.open(fileobj=io.BytesIO(checkout)) as archive:
    archive.extractall(sources / 'sources/ftebroom', filter='data')
module_name = 'fteplug_ftebroom_x64.dll' if windows else 'fteplug_ftebroom_amd64.so'
shutil.copy2(a.module, root / module_name)
shutil.copy2(a.csprogs, root/'ftebroom/csaddon.dat')
# Application defaults belong to this source revision, just like the updater.
for name in ('ftebroom.cfg', 'quake1.ent', 'update-ftebroom.py', 'update-ftebroom.ps1'):
    shutil.copy2(src/'runtime'/name, root/'ftebroom'/name)
# The draft template is embedded in the editor. Strip the obsolete loose
# copy from the staged runtime when repackaging an older release.
maps = root/'ftebroom/maps'
maps.mkdir(parents=True, exist_ok=True)
(maps/'mapping-jam-start.map').unlink(missing_ok=True)
shutil.copy2(src/'runtime/maps/mapping-jam-hub.map', maps/'mapping-jam-hub.map')
if a.engine:
    shutil.copy2(a.engine, root/('bin/fteqw64.exe' if windows else 'fteqw-gl64'))
    if not windows:
        shutil.copy2(a.engine, root/'tools/runtimes/fteqw-preview64')
    # Use the actual patched source files; exclude Git metadata and build output.
    tracked = set(subprocess.check_output(['git', 'ls-files', '-z'], cwd=a.engine_source).decode().split('\0'))
    # Engine patches may add source files that are absent from the pinned Git
    # tree. Include these exact build inputs without sweeping in build output.
    for patch in (src/'patches').glob('*.patch'):
        tracked.update(line[6:].split('\t')[0] for line in patch.read_text(encoding='utf-8').splitlines()
                       if line.startswith('+++ b/'))
    with zipfile.ZipFile(sources/'sources/fteqw-source.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
        for name in sorted(tracked):
            if name and (a.engine_source/name).is_file():
                archive.write(a.engine_source/name, name)
subprocess.run(['strip', str(root / module_name)], check=True)
if not windows:
    runpy.run_path(str(src/'scripts/package-jam-resource-worker.py'))['bundle'](src,root)
    shutil.copy2(src/'scripts/Launch-ReyondBroom.sh', root/'Launch-ReyondBroom.sh')
    (root/'Launch-ReyondBroom.sh').chmod(0o755)
    shutil.copy2(src/'docs/linux.md', root/'START-LINUX.md')
shutil.copy2(src / 'runtime/fonts/FTEBroom-CJK.otf', root / 'ftebroom/fonts/FTEBroom-CJK.otf')
shutil.copytree(src / 'docs', root / 'docs', dirs_exist_ok=True)
shutil.copytree(src / 'runtime/plants', root / 'ftebroom/plants', dirs_exist_ok=True)
shutil.copytree(src / 'runtime/characters', root / 'ftebroom/characters', dirs_exist_ok=True)
shutil.copytree(src / 'runtime/world-architect', root / 'ftebroom/world-architect', dirs_exist_ok=True)
shutil.copytree(src / 'runtime/texture-studio', root / 'ftebroom/texture-studio', dirs_exist_ok=True)
if a.texture_cli:
    destination = root / 'tools' / ('texture-studio.exe' if windows else 'texture-studio')
    shutil.copy2(a.texture_cli, destination)
    if not windows:
        destination.chmod(0o755)
if a.sound_cli:
    destination = root / 'tools' / ('rb-sound.exe' if windows else 'rb-sound')
    shutil.copy2(a.sound_cli, destination)
    if not windows:
        destination.chmod(0o755)
shutil.copytree(src / 'runtime/glsl', root / 'ftebroom/glsl', dirs_exist_ok=True)
character_textures = root / 'ftebroom/textures'
character_textures.mkdir(parents=True, exist_ok=True)
shutil.copy2(src / 'runtime/textures/reyond_character_detail_v3.png', character_textures)
shutil.copy2(src / 'runtime/textures/reyond_character_fabric_v4.png', character_textures)
(root/'ftebroom/ui').mkdir(parents=True,exist_ok=True)
shutil.copy2(src/'runtime/ui/update-splash.png',root/'ftebroom/ui/update-splash.png')
shutil.copy2(src / 'runtime/scripts/ftebroom.shader', root / 'ftebroom/scripts/ftebroom.shader')
if windows:
    shutil.rmtree(root / 'tools/audio')
    (root / 'tools/audio').mkdir()
    audio_sources = sources / 'tools/audio'
    shutil.rmtree(audio_sources, ignore_errors=True)
    audio_sources.mkdir(parents=True)
    for f in a.audio_dir.iterdir():
        if not f.is_file():
            continue
        destination = audio_sources if 'source' in f.name.lower() and f.suffix in ('.zip', '.xz', '.gz') else root / 'tools/audio'
        shutil.copy2(f, destination / f.name)
    for name in ['ffmpeg-8.0.1-source.tar.xz', 'lame-source.zip', 'ogg-source.zip', 'vorbis-source.zip']:
        assert (audio_sources / name).is_file(), name
    for name in ['FFmpeg-LGPL-2.1.txt', 'LAME-LGPL.txt', 'ogg-BSD.txt', 'vorbis-BSD.txt']:
        assert (root / 'tools/audio' / name).is_file(), name
revision = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=src, text=True).strip()
compiler = subprocess.check_output(['g++', '--version'], text=True).splitlines()[0]
shutil.copy2(src / 'THIRD-PARTY.md', root / 'THIRD-PARTY.md')
if a.texture_cli:
    include = subprocess.check_output(
        ['g++', '-dM', '-E', '-x', 'c++', '-'], input='#include <zlib.h>\n', text=True)
    zlib_version = re.search(r'^#define ZLIB_VERSION "([^"]+)"$', include, re.MULTILINE).group(1)
    zlib = Path(subprocess.check_output(
        ['g++', '-print-file-name=libz.a' if windows else '-print-file-name=libz.so'], text=True).strip())
    assert zlib.is_file(), 'Cannot identify linked zlib binary for the Texture Studio SBOM'

    def component(name, version, license_id, source, data):
        return {
            'type': 'library', 'name': name, 'version': version,
            'licenses': [{'license': {'id': license_id}}],
            'externalReferences': [{'type': 'vcs', 'url': source}],
            'hashes': [{'alg': 'SHA-256', 'content': sha(data)}],
        }

    vendor = src / 'native/third_party'
    components = [
        component('nlohmann/json', '3.12.0', 'MIT', 'https://github.com/nlohmann/json', vendor / 'json.hpp'),
        component('stb_image', '2.30', 'MIT', 'https://github.com/nothings/stb', vendor / 'stb_image.h'),
        component('stb_image_write', '1.16', 'MIT', 'https://github.com/nothings/stb', vendor / 'stb_image_write.h'),
        component('zlib', zlib_version, 'Zlib', 'https://github.com/madler/zlib', zlib),
    ]
    sbom = {'bomFormat': 'CycloneDX', 'specVersion': '1.6', 'version': 1, 'metadata': {
        'component': {'type': 'application', 'name': 'ReyondBroom Texture Studio', 'version': a.version},
        'properties': [{'name': 'reyondbroom:sourceRevision', 'value': revision},
                       {'name': 'reyondbroom:platform', 'value': a.platform}],
    }, 'components': components}
    for destination in (root, sources):
        (destination / 'texture-studio-sbom.json').write_text(json.dumps(sbom, indent=2) + '\n', encoding='utf-8')
info = (f'ReyondBroom {a.version}\nPlatform: {a.platform}\nEditor revision: {revision}\n'
        f'Editor compiler: {compiler}\nModule SHA256: {sha(root / module_name)}\n'
        + ('Engine rebuilt from pinned FTE sources with the current editor patch stack.\n' if a.engine else 'Engine retained from the verified base runtime.\n')+
        'Quake compilers updated to the verified ericw-tools pin. Other game compilers and plugins retained from the verified base runtime.\n'
        + ('Windows audio helper and its sources from the verified base archive.\n' if windows and a.test_only
           else 'Windows audio helper rebuilt from pinned sources.\n' if windows
           else 'System FFmpeg is used through the bundled wrapper.\n'))
if a.test_only:
    info += 'TEST ONLY. Local acceptance build.\n'
    (root / 'TEST-ONLY.txt').write_text('Local acceptance build. Do not distribute.\n', encoding='ascii')
(root / 'build-info.txt').write_text(info)
(sources / 'RELEASE-BUILD.txt').write_text(info + 'Build/QA: sources/ftebroom/.github/workflows/release-linux-ui-update.yml\n')
source_name = f'ReyondBroom-{a.version}-{a.platform}-Sources.zip'
source_location = 'beside this local test package.' if a.test_only else 'in the same GitHub release.\nhttps://github.com/reyond9079/ReyondBroom/releases'
(root / 'SOURCE-CODE.txt').write_text(f'Complete corresponding sources: {source_name}, {source_location}\nPreserve all licenses.\n')
with zipfile.ZipFile(out / source_name, 'w', zipfile.ZIP_DEFLATED) as archive:
    for f in sorted(sources.rglob('*')):
        if f.is_file():
            archive.write(f, f.relative_to(sources))
manifest = {f.relative_to(root).as_posix(): sha(f) for f in sorted(root.rglob('*')) if f.is_file() and f.name != 'distribution-manifest.json'}
(root / 'distribution-manifest.json').write_text(json.dumps(manifest, indent=2))
runtime_name = f'ReyondBroom-{a.version}-{a.platform}' + ('.zip' if windows else '.tar.gz')
if windows:
    with zipfile.ZipFile(out / runtime_name, 'w', zipfile.ZIP_DEFLATED) as archive:
        for f in sorted(root.rglob('*')):
            if f.is_file():
                archive.write(f, f.relative_to(out))
else:
    with tarfile.open(out / runtime_name, 'w:gz') as archive:
        archive.add(root, arcname=root.name)
for name in (runtime_name, source_name):
    (out / (name + '.sha256')).write_bytes((sha(out / name) + '  ' + name + '\n').encode('ascii'))
print(info)
