"""Bounded host model of one Pro SSD handoff. No native reader or grant path."""
from bisect import bisect_left
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct
import sys
from types import MappingProxyType

sys.path.insert(0, str(Path(__file__).resolve().parent))
from protection import require, storage_footprint
import pro121_efi_report as report
import pro121_efi_agents as agents
from bcm43602_requesters import baseline

PAGE = 4096
LIMIT = 1 << 39
ADDRESS = LIMIT - PAGE
ARENA = 0x120000000
END = ARENA + 256 * PAGE
SSD = 0x400
LIST = 0x74d03000
FIS = LIST + PAGE
# Additional writes to command headers are possible. Require RW even though
# the earlier idle source model considered list reads and FIS writes only.
NEEDS = {LIST: 3, FIS: 2}
PRIVATE = (0x100000000, 0x103000000)
# Inventory candidates, not evidence of bus master enable, routing or traffic.
CANDIDATES = frozenset(int(b, 16) << 8 | int(d, 16) << 3 | int(f)
                       for b, d, f in (k.replace('.', ':').split(':') for k in baseline())) - {0x10}
PHASES = ('efi', 'exit', 'loader', 'kernel', 'reclaim')


@dataclass(frozen=True)
class Frame:
    data: bytes
    generation: int = 1
    reserved: bool = True


@dataclass(frozen=True)
class Image:
    frames: dict
    root: int = ARENA
    irta: int = (END - PAGE) | 7
    status: int = 0xc3000000
    # Independent synthetic witnesses. Matching endpoint bytes cannot supply these.
    epoch: int = 1
    protected: bool = True
    caches_current: bool = True
    buffer_pins: tuple = (1, 1)

    def __post_init__(self):
        object.__setattr__(self, 'frames', MappingProxyType(dict(self.frames)))


def image(path):
    raw = path.read_bytes()
    require(0 < len(raw) < END - ARENA and len(raw) % PAGE == 0, 'fixture size')
    pages = {ARENA + i: Frame(raw[i:i+PAGE]) for i in range(0, len(raw), PAGE)}
    pages[END-PAGE] = Frame(bytes(PAGE))
    return Image(pages)


def inspect(im):
    """Strict subset of legacy VT-d. All indirect addresses are fixture dictionary keys."""
    require(im.status == 0xc3000000, 'unexpected remapping state')
    require(im.protected and im.epoch > 0 and im.caches_current, 'missing external witness')
    require(len(im.buffer_pins) == 2 and min(im.buffer_pins) > 0, 'SSD pin missing')
    roles, contexts, domains = {}, {}, {}
    owners = {}
    leaves = []
    work = 0

    def frame(addr, role):
        require(ARENA <= addr < END and addr % PAGE == 0, 'outside synthetic RAM')
        f = im.frames.get(addr)
        require(f is not None and f.reserved and f.generation > 0, 'unreserved table')
        require(isinstance(f.data, bytes) and len(f.data) == PAGE, 'short table')
        require(roles.setdefault(addr, role) == role, 'table role conflict')
        return f.data

    # IRTEs are opaque. Account for every backing page, without claiming
    # that this model verifies destinations or interrupt delivery.
    require(im.irta & ~(ADDRESS | 15) == 0, 'unsupported IRTA')
    length = 16 << ((im.irta & 15) + 1)
    for off in range(0, length, PAGE):
        frame((im.irta & ADDRESS) + off, 'interrupt')

    def entries(addr, role):
        for index, (low, high) in enumerate(struct.iter_unpack('<QQ', frame(addr, role))):
            if not low and not high:
                continue
            require(low & (PAGE-1) == 1 and low < LIMIT, 'unsupported ' + role)
            yield index, low & ADDRESS, high

    # Bus tables may be shared. Attribute each valid devfn to every referencing bus.
    for bus, context, high in entries(im.root, 'root'):
        require(high == 0, 'root reserved bits')
        contexts.setdefault(context, []).append(bus)
    for context, buses in contexts.items():
        for devfn, top, high in entries(context, 'context'):
            # Captured SAGAW=4 (48-bit adjusted, four levels), MGAW=39.
            # Only translated, non-ATS, nonzero 8-bit synthetic domains.
            domain = high >> 8
            require(0 < domain < 256 and high & 255 == 2, 'unsupported domain or width')
            require(domains.setdefault(domain, top) == top, 'conflicting domain roots')
            owner = owners.setdefault(top, set())
            owner.update(bus << 8 | devfn for bus in buses)
    require(any(SSD in group for group in owners.values()), 'missing SSD context')

    def walk(top, addr, shift, prefix, inherited):
        nonlocal work
        # Bound alias fanout independently of the count of unique table frames.
        work += 1
        require(work <= 256, 'walk budget')
        table = frame(addr, shift)
        for i, (word,) in enumerate(struct.iter_unpack('<Q', table)):
            if not word:
                continue
            src = prefix | i << shift
            dst = word & ADDRESS
            large = bool(word & 128)
            require(src < LIMIT and word & ~(ADDRESS | 131) == 0, 'address or flags')
            require(not large or shift in (21, 30), 'illegal large page')
            access = inherited & word & 3
            require(access, 'permission loss')
            if shift != 12 and not large:
                walk(top, dst, shift-9, src, access)
            else:
                size = 1 << shift
                require(dst % size == 0, 'misaligned leaf')
                leaves.append((top, src, dst, size, access))

    for top in owners:
        walk(top, top, 39, 0, 3)

    # Resolve by physical destination too. Earlier leaves may cover tables
    # discovered later, and different IOVAs may alias the SSD buffers.
    tables = sorted(roles)
    found, exposed, other = set(), set(), False
    for top, src, dst, size, access in leaves:
        end = dst + size
        require(bisect_left(tables, dst) == bisect_left(tables, end), 'DMA to table')
        require(end <= PRIVATE[0] or dst >= PRIVATE[1], 'private RAM reachable')
        group = owners[top]
        for target, need in NEEDS.items():
            if SSD in group and src <= target < src + size:
                require(src == dst and access & need == need, 'SSD mapping or rights')
                found.add(target)
            if dst <= target < end:
                require(src == dst, 'SSD alias')
                exposed.update(group - {SSD})
        if SSD in group and (src not in NEEDS or size != PAGE):
            other = True
    require(found == NEEDS.keys(), 'missing SSD leaf')
    # Bind physical location, role and reservation generation, even if identical
    # bytes reappear after an allocator reuse. Hash only supplied table frames.
    digest = hashlib.sha256()
    for addr in tables:
        digest.update(struct.pack('<Q', addr))
        digest.update(im.frames[addr].data)
    candidates = set().union(*owners.values()) & CANDIDATES
    return dict(requesters=sum(map(len, owners.values())), table_pages=len(tables),
                candidate_contexts=len(candidates), candidates_with_buffer_access=len(exposed & CANDIDATES),
                buffer_pins=im.buffer_pins,
                irta_pages=(length + PAGE - 1) // PAGE,
                tables=[(addr, roles[addr], im.frames[addr].generation) for addr in tables],
                digest=digest.hexdigest(), root=im.root, irta=im.irta, epoch=im.epoch,
                leaf_sizes=sorted({leaf[3] for leaf in leaves}), peer_buffer_access=len(exposed),
                other_ssd_destinations=other, grants=0)


def retained(history):
    """One synthetic hold, continuous through allocator reclaim. No release ticket."""
    require(tuple(stage for stage, _ in history) == PHASES, 'incomplete handoff')
    initial = inspect(history[0][1])
    require(not initial['peer_buffer_access'] and not initial['other_ssd_destinations'],
            'unconfined buffers or SSD')
    for _, im in history[1:]:
        require(inspect(im) == initial, 'table or lifetime changed')
    return initial


def replay(run):
    """Use the sealed native log to bind the two extents, never to invent table bytes."""
    receipt = (run / 'return.json').read_bytes()
    require(hashlib.sha256(receipt).hexdigest() == '8ae939af2ce246630fe60406c016c3687eac2e6add35439c5ef8cd00abd6a35f',
            'wrong paired return')
    record = json.loads(receipt)
    logs = {}
    for name in report.FILES:
        path = Path('evidence') / record['session'] / name
        data = (run / path).read_bytes()
        require(hashlib.sha256(data).hexdigest() == record['capture'][str(path)], 'log changed')
        logs[name] = data
    require(report.verify(record['session'], logs, record['release'], vtd=True) == 'consistent',
            'incomplete VT-d pair')
    inventory = agents.decode(logs['boot.log'].decode())['routes']['inventory']['kernel']
    require({k: (v['id'], v['cr']) for k, v in inventory.items()} ==
            {k: (v['id'], v['class_rev']) for k, v in baseline().items()}, 'inventory mismatch')
    footprint = storage_footprint(logs['boot.log'].decode().splitlines(), late=False, first=LIST)
    require(footprint['pinned_pages'] == list(map(hex, NEEDS)), 'wrong SSD buffers')
    return dict(release=record['release'], candidate_ids=len(CANDIDATES), pinned_pages=2,
                observed_bytes=footprint['reported_bytes'],
                translation_continuous=False, native_table_pages=None, native_context=None,
                native_permissions=None, grants=0)


if __name__ == '__main__':
    require(len(sys.argv) in (2, 3), 'expected fixture directory and optional paired archive')
    result = {}
    for name in ('ssd', 'peer', 'identity'):
        im = image(Path(sys.argv[1]) / name)
        audit = inspect(im)
        result[name] = {k: v for k, v in audit.items()
                        if k not in ('tables', 'root', 'irta', 'digest', 'epoch', 'buffer_pins')}
        try:
            retained([(stage, im) for stage in PHASES])
        except ValueError as exc:
            result[name]['retention_check'] = str(exc)
        else:
            result[name]['retention_check'] = 'conditional only'
    print(json.dumps(dict(synthetic=result, native=replay(Path(sys.argv[2])) if len(sys.argv) == 3 else None,
                          shared_unit_ready=False, grants=0), indent=2))
