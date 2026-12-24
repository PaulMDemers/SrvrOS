"""Stage or replay the Pro12,1 passive pair inventory. No installation."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

import hardware_boot as boot
import intel_display_capture as display
from bcm43602_inventory import inventory
from pro121_cycle import verify_exit
from pro121_efi_report import FILES, verify_snapshots

VERSION = boot.PRO121_CACHE_VERSION


def require(ok, what):
    if not ok:
        raise ValueError(what)


def stage(version=VERSION):
    profiles = {VERSION: 'pro121-cache', boot.PRO121_HELD_VERSION: 'pro121-held',
                boot.PRO121_PAT_VERSION: 'pro121-pat', boot.PRO121_PUBLISH_VERSION: 'pro121-publish',
                boot.PRO121_SELECT_VERSION: 'pro121-select', boot.PRO121_BALANCE_VERSION: 'pro121-balance',
                boot.PRO121_PATHS_VERSION: 'pro121-paths', boot.PRO121_HYBRID_VERSION: 'pro121-hybrid',
                boot.PRO121_DAMAGE_VERSION: 'pro121-damage', boot.PRO121_SHAPES_VERSION: 'pro121-shapes'}
    require(version in profiles, 'unexpected pair profile')
    profile = profiles[version]

    def git(*args):
        return subprocess.check_output(['git', *args], cwd=boot.ROOT, text=True).strip()

    head = git('rev-parse', 'HEAD')
    require(not git('status', '--porcelain'), 'dirty checkout')
    sources = {'loader/BOOTX64.EFI': 'limine-binary/BOOTX64.EFI',
               'srvros.elf': f'{profile}/srvros.elf',
               'initramfs.tar': 'pro121-controls-auto/initramfs.tar'}
    boot.STAGE.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=boot.STAGE) as tmp:
        image = Path(tmp)/'image'
        (image/'loader').mkdir(parents=True)
        for name, source in sources.items():
            shutil.copyfile(boot.ROOT/'build'/source, image/name)
        hashes = {name: boot.digest(image/name) for name in sources}
        release = boot.release_id(hashes, version)
        for name in ('limine.conf', 'loader/limine.conf'):
            (image/name).write_text(boot.limine_config(release, version))
            hashes[name] = boot.digest(image/name)
        manifest = dict(release=release, sha256=hashes, config_version=version,
                        git_head=head, git_dirty=False)
        (image/'manifest.json').write_text(json.dumps(manifest, indent=2))
        require(boot.verify(image, release) == manifest, 'stage did not verify')
        dest = boot.STAGE/release
        if not dest.exists():
            image.rename(dest)
        require(boot.verify(dest, release) == manifest, 'existing stage differs')
        return release


def checkpoints(text, *, held=False):
    rows = [line for line in text.splitlines() if line.startswith(
            ('pro121-cache:', 'pro121-private: checkpoint=', 'pro121-scan-end:', 'pro121-private: phase='))]
    require(len(rows) == (29 if held else 22), 'missing or duplicate cache observations')
    runs, elapsed = [], []
    last = 0
    for n in range(3 if held else 2):
        i = 19 if n == 2 else n*10
        if n < 2:
            require(rows[i].startswith(f'pro121-private: checkpoint={n} ') and
                rows[i+9].startswith(f'pro121-scan-end: checkpoint={n} views=1 '), 'unbracketed RAM census')
        header = re.fullmatch(rf'pro121-cache: checkpoint={n} signature=198356 bits=39 '
                              r'pat=(\d+) mtrrs=(\d+) begin=(\d+) end=(\d+)', rows[i+1])
        require(header, 'unexpected CPU or checkpoint')
        pat, count, begin, end = map(int, header.groups())
        require(last < begin < end <= begin+250000 and count <= 16 and pat < 1 << 64,
                'invalid checkpoint timing or CPU state')
        elapsed.append(end-begin)
        last = end
        types = [(pat >> (8*b)) & 255 for b in range(8)]
        require(all(t in (0, 1, 4, 5, 6, 7) for t in types), 'invalid PAT')
        strict = sum(1 << b for b, t in enumerate(types) if t == 0)
        effective = sum(1 << b for b, t in enumerate(types) if t != 1)
        require(strict and rows[i+8] == 'pro121-cache: complete=1 runs=6 absent_groups=3 pages=37 '
                f'strict={strict} effective={effective} writes=0 grant=0', 'incomplete UC or alias evidence')
        current = []
        for j in range(6):
            pages = (1400, 1400, 1360)[j % 3]
            ram = re.fullmatch(rf'pro121-cache: run={j} pages={pages} leaves=([1-9]\d*) '
                               r'sizes=([1-7]) nx=([01]) index=([0-7]) checks=[1-9]\d* wb=1 unique=1',
                               rows[i+2+j])
            require(ram and int(ram[1]) <= pages and types[int(ram[4])] == 6, 'invalid private WB run')
            current.append(rows[i+2+j])
        if n:
            require((pat, count, current) == runs[0], 'CPU or RAM alias drift')
        runs.append((pat, count, current))
    if held:
        require(rows[28].startswith('pro121-private: phase=6 reason=0 '), 'missing held return')
    else:
        require(rows[20].startswith('pro121-private: phase=6 reason=0 ') and
            rows[21] == 'pro121-cache: result=1 ring=1 sealed=1 wake=0 writes=0 grants=0',
            'missing release or ring protection')
    return dict(wb_pages=8320, absent_table_pages=35, absent_controls=2,
                strict_uc_indices=[i for i in range(8) if strict & (1 << i)],
                effective_uc_indices=[i for i in range(8) if effective & (1 << i)],
                elapsed_us=elapsed, grants=0, gpu_visibility_verified=False, flip_allowed=False)


def replay(folder, release):
    logs = {name: (folder/name).read_bytes() for name in FILES}
    return replay_logs(folder.name, logs, release)


def replay_logs(session, logs, release, *, publish=False, selective=False, balanced=False, paths=False, hybrid=False,
                damage=False, shapes=False):
    text = verify_snapshots(session, logs, release).decode()
    require(all(logs[name].count(b'pro121-cache:') == 17 for name in FILES), 'late cache records')
    require(all(logs[name].count(b'pro121-publish:') == (13 if publish else 0) for name in FILES),
            'missing, late or unexpected publication records')
    require(not selective or publish, 'selective profile requires full publication')
    require(all(logs[name].count(b'pro121-select:') == (19 if selective else 0) for name in FILES),
            'missing, late or unexpected selective flush records')
    require(not balanced or (publish and not selective), 'balanced profile requires separate publication')
    require(all(logs[name].count(b'pro121-balance:') == (379 if balanced else 0) for name in FILES),
            'missing, late or unexpected alternating flush records')
    require(not paths or (publish and not selective and not balanced), 'unexpected complete path profile')
    require(all(logs[name].count(b'pro121-paths:') == (379 if paths else 0) for name in FILES),
            'missing, late or unexpected complete update records')
    require(not hybrid or (publish and not any((selective, balanced, paths))), 'unexpected hybrid profile')
    require(all(logs[name].count(b'pro121-hybrid:') == (385 if hybrid else 0) for name in FILES),
            'missing, late or unexpected hybrid update records')
    require(not damage or (publish and not any((selective, balanced, paths, hybrid))), 'unexpected damage profile')
    require(not shapes or (publish and not any((selective, balanced, paths, hybrid, damage))),
            'unexpected shapes profile')
    require(all(logs[name].count(b'pro121-shapes:') == int(shapes) and
                logs[name].count(b'pro121-damage:') == int(damage) and
                logs[name].count(b'p121d:') == (2234 if shapes else 1272 if damage else 0) for name in FILES),
            'missing, late or unexpected damage records')
    version = (boot.PRO121_SHAPES_VERSION if shapes else boot.PRO121_DAMAGE_VERSION if damage else boot.PRO121_HYBRID_VERSION if hybrid
               else boot.PRO121_PATHS_VERSION if paths
               else boot.PRO121_BALANCE_VERSION if balanced
               else boot.PRO121_SELECT_VERSION if selective
               else boot.PRO121_PUBLISH_VERSION if publish else VERSION)
    cmd = boot.limine_config(release, version).split('cmdline: ')[1].splitlines()[0]
    require([s for s in text.splitlines() if s.startswith('cmdline:')] == ['cmdline: '+cmd],
            'wrong cache recipe')
    require([s for s in text.splitlines() if s.startswith('intel-boot-claim:')] == [
        'intel-boot-claim: v=1 policy=2 client=2 immutable=1 hardware_ownership=0 managed_pages=0'],
        'wrong display observer')
    require(not re.search(r'^pro121-(gt|wake|traffic|retire|port|queue|controls|init|upload-check|held|pat):',
                          text, re.M), 'unexpected active probe')
    verify_exit(text)
    dma = inventory(text, release, require_pins=True)
    require(not dma['translation'] and not dma['live_allowed'], 'unexpected DMA state')
    cap = display.capture_result(text, pro121=True)
    require(cap and cap['observation_complete'], 'display observation incomplete')
    backing = display.pro121_backing(text, cap['inherited_layout'])
    fences = display.pro121_fences(text, backing)
    psr = display.pro121_psr(text, fences)
    cpu = display.pro121_cpu(text, fences, psr)
    display.pro121_private(text, cpu, require_pair=True)
    classification = display.pro121_classification(text, display.pro121_page(text), fences)
    display.pro121_shared(text, classification, fences, psr)
    return checkpoints(text)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--stage', action='store_true')
    group.add_argument('--replay', nargs=2, metavar=('SESSION_DIRECTORY', 'RELEASE'))
    args = parser.parse_args()
    if args.stage:
        print(stage())
    else:
        print(json.dumps(replay(Path(args.replay[0]), args.replay[1]), indent=2))
