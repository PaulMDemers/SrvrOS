"""Check the transcribed ALIAS block against this boot's release.

Copy this helper alongside the local manifest before the attended trial.
The standalone decoder accepts only the physical profile, never a VM block.
"""
import json
from pathlib import Path
import re
import sys
import zlib

TARGET = 0xfed91000
# Same rows and columns as x86_cache_page. Enabled MTRRs only.
EFFECTIVE = {0: [0, 1, 0, 0, 0, 0], 1: [0, 1, 0, 0, 1, 1],
             4: [0, 1, 4, 5, 4, 0], 5: [0, 1, 4, 5, 5, 1], 6: [0, 1, 4, 5, 6, 0]}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def checksum(lines):
    data = ''.join(line + '\r\n' for line in lines).encode('ascii')
    return f'CRC={zlib.crc32(data):08x} No VT-d read. Loader stopped.'


def decode(text, release, profile='ALIAS'):
    lines = text.splitlines()
    require(len(lines) in (4, 5) and re.fullmatch('[0-9a-f]{16}', release)
            and lines[0] == f'PRO STOP {profile} {release} x2', 'Wrong release, profile or incomplete observation')
    require(lines[-1] == checksum(lines[:-1]), 'Transcription checksum mismatch')
    header = re.fullmatch(r'T=([0-9]+) N=([12]) nonUC=([012]) WP=([01]) UC=([a-f0-9]{1,2})', lines[1])
    require(header, 'Bad summary')
    tables, count, conflicts, wp = map(int, header.groups()[:4])
    mask = int(header[5], 16)
    require(1 <= tables <= 2048 and len(lines) == count + 3, 'Incorrect visit or mapping count')
    mappings = {}
    selectors = {}
    for kind, row in zip('IA', lines[2:-1]):
        leaf = re.fullmatch(kind + r'=([0-9a-f]{16}) L=([123]) WUX=([01])([01])([01]) i=([0-7]) MPE=([01456])([014567])([01456])', row)
        require(leaf, 'Malformed mapping')
        va = int(leaf[1], 16)
        level, write, user, execute, index, mt, pt, et = map(int, leaf.groups()[1:])
        size = 1 << (12 + 9 * (level - 1))
        require(va >> 47 in (0, 0x1ffff) and va % size == TARGET % size and
                (va == TARGET) == (kind == 'I'), 'Noncanonical, duplicate or wrong leaf offset')
        require(et == EFFECTIVE[mt][[0, 1, 4, 5, 6, 7].index(pt)] and
                bool(mask & (1 << index)) == (pt == 0) and selectors.setdefault(index, pt) == pt,
                'Inconsistent cache policy')
        mappings[kind] = dict(address=leaf[1], leaf_bytes=size, writable=write, user=user,
                              executable=execute, index=index, mtrr=mt, pat=pt, effective=et)
    require(len({m['mtrr'] for m in mappings.values()}) == 1 and
            sum(m['effective'] != 0 for m in mappings.values()) == conflicts, 'Inconsistent aliases')
    return dict(release=release, profile=profile, samples=2, tables=tables, wp=wp, uc_mask=mask,
                non_uc=conflicts, mappings=mappings, post_exit_verified=False, grants=0)


def example(release, profile):
    # Synthetic inputs. The VM must reproduce the entire block including CRC.
    pair = profile == 'MODEL'
    lines = [f'PRO STOP {profile} {release} x2',
             'T=6 N=2 nonUC=0 WP=1 UC=8' if pair else 'T=11 N=1 nonUC=0 WP=1 UC=88',
             'I=00000000fed91000 L=2 WUX=101 i=0 MPE=060']
    if pair:
        lines.append('A=ffff8000fed91000 L=1 WUX=000 i=3 MPE=000')
    return '\n'.join(lines + [checksum(lines)])


def test():
    release = '0000000000000001'
    pair = example(release, 'MODEL')
    single = example(release, 'OVMF')
    assert decode(pair, release, 'MODEL')['mappings']['A']['address'] == 'ffff8000fed91000'
    assert 'A' not in decode(single, release, 'OVMF')['mappings']
    body = pair.splitlines()[:-1]
    body[0] = body[0].replace('MODEL', 'ALIAS')
    def block(rows):
        return '\n'.join(rows + [checksum(rows)])
    good = block(body)
    assert decode(good, release)['mappings']['A']['index'] == 3
    bad = [pair, single, good[:-1], good + good, good.replace('8000', '8001'), block(body[:-1])]
    for a, b in [('ffff8000', '00008000'), ('ffff8000', '00000000'), ('fed91000', 'fed91001'),
                 ('i=3', 'i=0'), ('MPE=000', 'MPE=006'), ('nonUC=0', 'nonUC=1'),
                 ('x2', 'x1'), ('UC=8', 'UC=0'), (release, '0000000000000002')]:
        bad.append(block([line.replace(a, b) for line in body]))
    for text in bad:
        try:
            decode(text, release)
        except ValueError:
            continue
        raise AssertionError(text)
    print(f'PASS alias report and {len(bad)} invalid transcriptions rejected')


if __name__ == '__main__':
    if sys.argv[1:] == ['--test']:
        test()
    else:
        manifest = json.loads(Path(__file__).with_name('manifest.json').read_text())
        print(json.dumps(decode(Path(sys.argv[1]).read_text(), manifest['release']), indent=2))
