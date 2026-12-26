"""Host-only reservation ledger. No calls to firmware, devices or the allocator."""
from dataclasses import dataclass
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from ssd_context import ARENA, END, LIMIT, PAGE, Image, inspect, require

# All evidence here is synthetic. A memory type does not establish ownership.
PHASES = ('before-load', 'before-start', 'exit', 'loader', 'before-pmm', 'reclaim')


@dataclass(frozen=True)
class Region:
    start: int
    end: int
    kind: str


@dataclass(frozen=True)
class View:
    boot: int
    key: int
    regions: tuple
    # Independent producer witness, including reservation generation.
    holds: tuple
    image: Image


@dataclass(frozen=True)
class Claim:
    boot: int
    epoch: int
    root: int
    irta: int
    pages: tuple
    digest: str
    buffer_pins: tuple


def span(start, end):
    require(0 <= start < end <= LIMIT and not (start | end) % PAGE, 'invalid range')


def check(view, phase, backing):
    """Require an independently held, non-allocatable source before decoding bytes."""
    require(view.boot > 0 and view.key > 0, 'missing boot or map key')
    require(0 < len(view.regions) <= 2048 and 0 < len(view.holds) <= 256, 'map budget')
    prev = 0
    for r in view.regions:
        span(r.start, r.end)
        require(prev <= r.start, 'overlapping or unsorted map')
        prev = r.end
    require(backing in ('nvs', 'reserved'), 'unknown reservation profile')
    expected = ('efi-' if phase in PHASES[:3] else 'limine-') + backing
    if phase == 'loader':
        expected = 'loader-held'
    approved = {}
    for addr, owner, generation in view.holds:
        require(ARENA <= addr < END and addr % PAGE == 0 and addr not in approved,
                'invalid or duplicate reservation')
        require(owner == 'remapper' and generation > 0, 'foreign or unowned page')
        require(any(r.kind == expected and r.start <= addr and addr + PAGE <= r.end
                    for r in view.regions), 'page outside reservation')
        approved[addr] = generation
    # No indirect pointer can add a page to the trusted read set.
    im = view.image
    require(approved.keys() == im.frames.keys() and all(
        f.reserved and approved[a] == f.generation for a, f in im.frames.items()),
        'uncovered or stale frame')
    audit = inspect(im)
    require(len(audit['tables']) == len(approved), 'unreferenced reservation')
    return Claim(view.boot, audit['epoch'], audit['root'], audit['irta'],
                 tuple(audit['tables']), audit['digest'], audit['buffer_pins'])


class Handoff:
    """All observations belong to one uninterrupted synthetic hold.

    A stale ExitBootServices key permits one fresh observation. No stage
    advances during retry. A failed check never releases backing pages.
    """
    def __init__(self, first, *, backing='nvs'):
        self.backing = backing
        self.claim = check(first, PHASES[0], backing)
        self.pinned = frozenset(addr for addr, _, _ in self.claim.pages)
        self.phase = 0
        self.key = first.key
        self.regions = first.regions
        self.retry = False
        self.failed = False

    def advance(self, phase, view, *, attempted_key=None):
        require(not self.failed, 'quarantined')
        self.failed = True
        require(self.phase + 1 < len(PHASES) and phase == PHASES[self.phase + 1],
                'unexpected stage')
        require(check(view, phase, self.backing) == self.claim, 'reservation drift')
        if phase in ('before-start', 'exit'):
            # The EFI key is opaque. Only compare for equality.
            require(self.regions == view.regions or view.key != self.key, 'stale EFI map')
        self.regions = view.regions
        self.key = view.key
        if phase == 'exit':
            require(attempted_key is not None, 'missing exit key')
            if attempted_key != view.key:
                require(attempted_key > 0 and not self.retry, 'exit retry exhausted')
                self.retry = True
                self.failed = False
                return False
        else:
            require(attempted_key is None, 'unexpected exit key')
        self.phase += 1
        self.failed = False
        return True

    def available(self, start, end):
        """Test an allocation candidate in the current map. Never edit the map."""
        require(not self.failed, 'quarantined')
        span(start, end)
        kind = 'conventional' if self.phase < 2 else 'usable'
        # Freeze at exit until the loader has carried every exclusion
        # into its own allocation map. Its free runs may then be used.
        return (self.phase != 2 and not any(start <= pa < end for pa in self.pinned)
                and any(r.kind == kind and r.start <= start and end <= r.end
                        for r in self.regions))
