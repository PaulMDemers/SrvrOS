"""Host-only AHCI continuity rehearsal. No physical reads or live provider."""
import argparse
from dataclasses import dataclass, replace
import json
from pathlib import Path

import pro121_vtd as v

# Device-relative permissions. These addresses exist only in the C fixture.
READ, WRITE = 1, 2
CL, FIS = 0x3100000, 0x3102000
RID = 0x400


@dataclass(frozen=True)
class Command:
    slot: int
    table: int
    disk_write: bool
    # Synthetic physical region descriptors as (address, byte count).
    regions: tuple


COMMANDS = (Command(0, 0x3104000, False, ((0x3108e00, 1024),)),
            Command(7, 0x3106000, True, ((0x310c000, 512),)))


def footprint(commands):
    """Derive reachable whole pages without following a pointer or reading data."""
    pages = {}
    slots = set()

    def add(base, size, access):
        v.require(size > 0 and 0x3100000 <= base < base + size <= 0x310d000,
                  'outside synthetic allocation')
        for page in range(base & -v.PAGE, base + size, v.PAGE):
            # Conservative single-purpose pages, including unused padding.
            v.require(page not in pages, 'shared or overlapping SSD page')
            pages[page] = access

    add(CL, 1024, READ | WRITE)
    add(FIS, 256, WRITE)
    for command in commands:
        v.require(0 <= command.slot < 32 and command.slot not in slots, 'invalid slot')
        slots.add(command.slot)
        v.require(command.table % 128 == 0 and 1 <= len(command.regions) <= 248,
                  'invalid synthetic command table')
        add(command.table, 128 + 16 * len(command.regions), READ)
        for base, size in command.regions:
            v.require(not base % 2 and not size % 2 and 0 < size <= 1 << 22,
                      'invalid transfer extent')
            add(base, size, READ if command.disk_write else WRITE)
    return pages


@dataclass(frozen=True)
class Frame:
    phase: str
    serial: int
    epoch: int
    pins: frozenset
    commands: tuple
    paths: tuple
    command_list: int = CL
    received_fis: int = FIS
    slot_mask: int = 0
    controller_running: bool = True
    submissions_frozen: bool = True
    firmware_excluded: bool = True
    descriptor_hold: bool = True
    routing_stable: bool = True
    exclusive_whole_pages: bool = True
    no_translation_gap: bool = True
    prior_commands_drained: bool = True
    acknowledged: bool = True


def possible_paths(phase):
    # Conservative synthetic window of uncertainty, not a hardware timeline.
    index = v.PHASES.index(phase)
    if index < v.PHASES.index('root_selection'):
        return ('inherited',)
    if index > v.PHASES.index('translation_ack'):
        return ('candidate',)
    return ('inherited', 'candidate')


def trace(commands):
    pins = frozenset(footprint(commands))
    return [Frame(phase, i, 1, pins, commands, possible_paths(phase)) for i, phase in enumerate(v.PHASES, 1)]


def trial(image, commands, frames, *, epoch=1):
    """Other requesters' holds are hypothetical. Engines stay on throughout."""
    expected = footprint(commands)
    v.require(epoch > 0, 'invalid epoch')
    tables, count = v.decode(image, ssd_pages=expected)
    # Enumerate one possible receive write per route at each boundary.
    # A write can complete at any later phase, even after the route changes.
    # Store only symbolic targets and generations. No FIS contents exist.
    outstanding = []
    completions = 0
    completed = []
    exposed = False
    for i, phase in enumerate(v.PHASES, 1):
        exposed |= phase == 'root_selection'
        frame = frames[i-1] if i <= len(frames) else None
        reason = None
        if not frame or (frame.phase, frame.serial, frame.epoch) != (phase, i, epoch):
            reason = 'missing or stale evidence'
        elif not frame.acknowledged:
            reason = 'ambiguous acknowledgement'
        elif (frame.command_list, frame.received_fis) != (CL, FIS) or frame.commands != commands:
            reason = 'address or descriptor drift'
        elif not frame.exclusive_whole_pages or frame.pins != frozenset(expected):
            reason = 'allocation ownership lost'
        elif not (frame.controller_running and frame.submissions_frozen and frame.firmware_excluded
                  and frame.descriptor_hold and frame.routing_stable):
            reason = 'continuous hold lost'
        elif frame.slot_mask:
            reason = 'unexpected active or issued slot'
        elif (not frame.prior_commands_drained or not frame.no_translation_gap
              or frame.paths != possible_paths(phase)):
            reason = 'ordering or continuity unproved'
        elif i == len(v.PHASES) and len(frames) != i:
            reason = 'extra evidence'
        if reason:
            return dict(outcome='retain_both_roots' if exposed else 'preserve_inherited',
                        failed=phase, reason=reason, pins_released=0, completed=completed)
        for path in frame.paths:
            if path == 'candidate':
                v.require(tables[RID, FIS] == WRITE and tables[RID, CL] == READ | WRITE,
                          'lost asynchronous access')
            outstanding.append((frame.epoch, frame.received_fis, path))
        for generation, target, _ in outstanding:
            v.require(generation == frame.epoch and target == FIS and target in frame.pins,
                      'delayed receive lost its destination')
            completions += 1
        completed.append(phase)
    return dict(outcome='synthetic_continuity_only', completed=completed, pins_released=0,
                receive_completion_cases=completions, possible_late_writes=len(outstanding),
                safe_to_reclaim=False, table_pages=count, ssd_pages=len(expected), total_leaves=len(tables))


def fault_matrix(image, commands):
    frames = trace(commands)
    success = trial(image, commands, frames)
    v.require(success['outcome'] == 'synthetic_continuity_only', 'reference trace failed')
    faults = dict(epoch=2, serial=0, pins=frozenset({CL}), command_list=FIS, received_fis=CL,
                  commands=() if commands else COMMANDS, slot_mask=1, controller_running=False,
                  submissions_frozen=False, firmware_excluded=False, descriptor_hold=False,
                  routing_stable=False, prior_commands_drained=False, paths=(),
                  exclusive_whole_pages=False, no_translation_gap=False, acknowledged=False)
    counts = dict(preserve_inherited=0, retain_both_roots=0)
    for i, frame in enumerate(frames):
        for field, value in faults.items():
            bad = frames.copy()
            bad[i] = replace(frame, **{field: value})
            result = trial(image, commands, bad)
            v.require(result.get('failed') == frame.phase and not result['pins_released'],
                      'missed continuity failure')
            counts[result['outcome']] += 1
    return dict(reference=success, failures=counts)


def simulate(folder, release):
    # The strict parent replay validates the PCI identities, SSD pins, Wi-Fi
    # fence, active engines, desktop exit and all three archived log hashes.
    parent = v.simulate(folder, release)
    v.require(parent['observation']['outcome'] == 'preserve_inherited', 'unexpected parent state')
    evidence = parent['ssd_observation']
    v.require(evidence['extent_bytes'] == [1024, 256] and evidence['issued_or_active'] == [0, 0],
              'different inherited AHCI profile')
    images = v.build_images('frozen', 'commands')
    missing = sorted(set(footprint(COMMANDS)) - set(footprint(())))
    return dict(session=folder.name, release=release, archived=evidence,
                observation='preserve_inherited', missing_proofs=[
                    'exclusive use of entire pinned pages including padding',
                    'continuous firmware and command submission exclusion',
                    'stable complete descriptor and payload inventory',
                    'prior transfer drain and uninterrupted receive writes across translation change'],
                synthetic_frozen=fault_matrix(images['frozen'], ()),
                synthetic_prepared=fault_matrix(images['commands'], COMMANDS),
                synthetic_uncovered_pages=len(missing), wifi_context=False,
                native_transition_allowed=False, native_retirement_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    print(json.dumps(simulate(args.session, args.release), indent=2))
