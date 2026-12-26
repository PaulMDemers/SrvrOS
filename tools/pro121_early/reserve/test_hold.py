"""Inject faults at each boundary, including pages used only by a peer."""
from dataclasses import replace
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from hold import ARENA, END, LIMIT, PAGE, PHASES, Handoff, Region, View
from ssd_context import ADDRESS, image, inspect

DIR = Path(sys.argv.pop(1))


def views(im):
    holds = tuple((a, 'remapper', f.generation) for a, f in im.frames.items())
    first_free = ARENA + PAGE * (len(holds)-1)
    for i in range(len(PHASES)):
        typ, free = ('efi-nvs', 'conventional') if i < 3 else ('limine-nvs', 'usable')
        if PHASES[i] == 'loader':
            typ = 'loader-held'
        regions = (Region(ARENA, first_free, typ), Region(first_free, END-PAGE, free),
                   Region(END-PAGE, END, typ))
        yield View(71, i+1, regions, holds, im)


def step(h, i, v):
    return h.advance(PHASES[i], v, attempted_key=v.key if i == 2 else None)


def run(series, backing='nvs'):
    h = Handoff(series[0], backing=backing)
    for i, v in enumerate(series[1:], 1):
        if not step(h, i, v):
            raise AssertionError('unexpected retry')
    return h


def scatter(im):
    """Relocate only indirect tables, keeping the two reported pages fixed."""
    targets = {ARENA + i*PAGE: ARENA + (251 - i*19)*PAGE for i in range(1, 11)}
    frames = {}
    for addr, role, _ in inspect(im)['tables']:
        f = im.frames[addr]
        data = bytearray(f.data)
        if role in ('root', 'context', 39, 30, 21):
            stride = 16 if role in ('root', 'context') else 8
            for i in range(0, PAGE, stride):
                word, = struct.unpack_from('<Q', data, i)
                if word:
                    struct.pack_into('<Q', data, i, targets[word & ADDRESS] | (word & ~ADDRESS))
        frames[targets.get(addr, addr)] = replace(f, data=bytes(data))
    return replace(im, frames=frames)


def scattered_views(im):
    for phase, v in zip(PHASES, views(im)):
        kind = 'efi-reserved' if phase in PHASES[:3] else 'limine-reserved'
        if phase == 'loader':
            kind = 'loader-held'
        regions = tuple(Region(a, a+PAGE, kind) for a in sorted(im.frames))
        yield replace(v, regions=regions)


class Reservation(unittest.TestCase):
    def setUp(self):
        self.all = tuple(views(image(DIR / 'peer')))

    def test_reserved_children(self):
        im = scatter(self.all[0].image)
        series = tuple(scattered_views(im))
        h = run(series, 'reserved')
        self.assertEqual(set(im.frames), h.pinned)
        self.assertEqual(len(h.pinned), 12)
        self.assertEqual(inspect(im)['requesters'], 2)
        self.assertEqual(im.root, ARENA)
        self.assertEqual(im.irta, (END-PAGE) | 7)
        with self.assertRaisesRegex(ValueError, 'outside reservation'):
            run(series)  # Original NVS profile stays strict.
        for i, v in enumerate(series):
            for j in range(1, 11):
                # Neither the two endpoint descriptors nor the pointers change.
                child = v.regions[j]
                for kind in ('usable', 'reclaimable', 'efi-nvs', 'limine-nvs'):
                    bad = replace(v, regions=v.regions[:j] + (replace(child, kind=kind),)
                                  + v.regions[j+1:])
                    with self.subTest(phase=i, child=j, kind=kind), self.assertRaisesRegex(
                            ValueError, 'outside reservation'):
                        run(series[:i] + (bad,) + series[i+1:], 'reserved')
                # Removing both hold and bytes must stop the indirect walk.
                holds = tuple(row for row in v.holds if row[0] != child.start)
                frames = dict(im.frames)
                del frames[child.start]
                missing = replace(v, holds=holds, image=replace(im, frames=frames))
                with self.assertRaisesRegex(ValueError, 'unreserved table'):
                    run(series[:i] + (missing,) + series[i+1:], 'reserved')

    def test_layouts_and_allocation_boundaries(self):
        for shape, n in (('ssd', 7), ('peer', 12), ('identity', 10)):
            sequence = list(views(image(DIR / shape)))
            h = Handoff(sequence[0])
            self.assertEqual(len(h.pinned), n)
            for i, v in enumerate(sequence):
                if i:
                    self.assertTrue(step(h, i, v))
                for a in h.pinned:
                    self.assertFalse(h.available(a, a+PAGE))
                    self.assertFalse(h.available(a-PAGE, a+PAGE))
                self.assertEqual(h.available(ARENA+(n-1)*PAGE, END-PAGE), i != 2)
                self.assertFalse(h.available(END-2*PAGE, END))
            for start, end in ((END, END), (1, PAGE), (0, LIMIT+PAGE), (-PAGE, 0)):
                with self.assertRaises(ValueError):
                    h.available(start, end)

    def test_every_table_and_stage(self):
        count = 0
        for i, v in enumerate(self.all):
            for j, (a, _, g) in enumerate(v.holds):
                # Split the descriptor to isolate exactly this page.
                r = next(r for r in v.regions if r.start <= a < r.end)
                left = (Region(r.start, a, r.kind),) if a > r.start else ()
                right = (Region(a+PAGE, r.end, r.kind),) if a+PAGE < r.end else ()
                k = v.regions.index(r)
                def substitute(mid):
                    return replace(v, regions=v.regions[:k] + left + mid + right + v.regions[k+1:])
                bad = [substitute(())]
                for kind in ('conventional', 'usable', 'reclaimable', 'mmio'):
                    bad.append(substitute((Region(a, a+PAGE, kind),)))
                for part in ((), ((a, 'other', g),), ((a, 'remapper', g+1),)):
                    bad.append(replace(v, holds=v.holds[:j] + part + v.holds[j+1:]))
                for fault in bad:
                    with self.subTest(stage=i, addr=a, case=count), self.assertRaises(ValueError):
                        run(self.all[:i] + (fault,) + self.all[i+1:])
                    count += 1
        self.assertEqual(count, 576)

    def test_map_validation(self):
        v = self.all[0]
        r = v.regions[0]
        for extra in (dict(regions=(r,)+v.regions), dict(regions=v.regions[::-1]),
                      dict(regions=(replace(r, end=r.end-1),)+v.regions[1:]),
                      dict(regions=v.regions*700), dict(key=0), dict(boot=0),
                      dict(holds=v.holds+v.holds[:1])):
            with self.assertRaises(ValueError):
                Handoff(replace(v, **extra))

    def test_exit_and_quarantine(self):
        a, b, c, loader, d, e = self.all
        h = Handoff(a)
        step(h, 1, b)
        self.assertFalse(h.advance('exit', c, attempted_key=b.key))
        self.assertEqual(h.phase, 1)
        self.assertTrue(h.advance('exit', c, attempted_key=c.key))
        step(h, 3, loader)
        step(h, 4, d)
        step(h, 5, e)
        # A second stale key or any table loss permanently refuses the sequence.
        for bad in (c, replace(c, holds=c.holds[:-1]), replace(c, boot=99),
                    replace(c, image=replace(c.image, epoch=2))):
            h = Handoff(a)
            held = h.pinned
            step(h, 1, b)
            self.assertFalse(h.advance('exit', c, attempted_key=b.key))
            with self.assertRaises(ValueError):
                h.advance('exit', bad, attempted_key=b.key if bad is c else c.key)
            self.assertTrue(h.failed)
            self.assertEqual(held, h.pinned)
            with self.assertRaisesRegex(ValueError, 'quarantined'):
                step(h, 2, c)

    def test_changed_key_and_split(self):
        a, b, c, loader, d, e = self.all
        start, free, last = b.regions
        used = Region(free.start, free.start+PAGE, 'loader')
        # A disjoint loader allocation is valid with a fresh map.
        moved = replace(b, regions=(start, used, replace(free, start=used.end), last))
        h = Handoff(a)
        step(h, 1, moved)
        self.assertFalse(h.available(used.start, used.end))
        step(h, 2, replace(c, regions=moved.regions))
        # A split at page boundaries is valid when both parts stay NVS.
        first = d.regions[0]
        split = replace(d, regions=(replace(first, end=ARENA+PAGE),
                        replace(first, start=ARENA+PAGE)) + d.regions[1:])
        step(h, 3, loader)
        step(h, 4, split)
        step(h, 5, e)
        with self.assertRaisesRegex(ValueError, 'stale EFI map'):
            step(Handoff(a), 1, replace(moved, key=a.key))
        with self.assertRaisesRegex(ValueError, 'unexpected stage'):
            step(Handoff(a), 4, d)

    def test_opaque_key_and_loader_work(self):
        a, b, c, loader, d, e = self.all
        h = Handoff(replace(a, key=100))
        step(h, 1, replace(b, key=80))
        self.assertFalse(h.advance('exit', c, attempted_key=80))
        self.assertTrue(h.advance('exit', c, attempted_key=c.key))
        self.assertFalse(h.available(ARENA+12*PAGE, ARENA+13*PAGE))
        step(h, 3, loader)
        # A loader can use the hole, but cannot round a run over either edge.
        self.assertTrue(h.available(ARENA+11*PAGE, END-PAGE))
        self.assertFalse(h.available(ARENA+10*PAGE, END-PAGE))
        self.assertFalse(h.available(ARENA+11*PAGE, END))
        step(h, 4, d)
        step(h, 5, e)
        # The final map alone cannot repair a temporary loss in the loader.
        bad = replace(loader, regions=(Region(ARENA, END, 'usable'),))
        with self.assertRaisesRegex(ValueError, 'outside reservation'):
            run((a, b, c, bad, d, e))


if __name__ == '__main__':
    unittest.main()
