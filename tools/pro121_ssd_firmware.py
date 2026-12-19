"""Offline submission-exclusion audit. Never accesses PCI, AHCI or firmware."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import re

from hardware_boot import limine_config
from pro121_vtd import inventory, receipt, require, simulate

PREFIX = 'ahci 0000:04:00.0: '
PROFILE = 'ram-usb-v1-pro121-auto-desktop-8adf57e0'


def linux_history(rows, cached):
    """Cross-check an exported Linux capability snapshot against journal records."""
    require(cached['bdf'] == '0000:04:00.0' and cached['pci_id'] == '144d:a801'
            and cached['driver'] == 'ahci', 'wrong Linux controller')
    cap2 = cached['cap2']
    require(type(cap2) is int and 0 <= cap2 < 0xffffffff, 'invalid CAP2')
    records = defaultdict(dict)
    for row in rows:
        message, boot = row['MESSAGE'], row['_BOOT_ID']
        require(re.fullmatch('[0-9a-f]{32}', boot) and message.startswith(PREFIX),
                'wrong boot or controller')
        payload = message[len(PREFIX):]
        if payload.startswith('flags: '):
            key, value = 'boh', 'boh' in payload.split()[1:]
            require('64bit' in payload.split()[1:], 'missing controller flags')
        else:
            require(payload == 'AHCI vers 0001.0300, 32 command slots, 6 Gbps, SATA mode',
                    'unexpected AHCI profile')
            key, value = 'slots', 32
        require(key not in records[boot], 'duplicate Linux record')
        records[boot][key] = value
    require(cached['boot'] in records and all(len(r) == 2 for r in records.values()),
            'missing Linux record')
    require(records[cached['boot']]['boh'] == bool(cap2 & 1), 'inconsistent BOH indication')
    return dict(boots=len(records), boots_reporting_boh=sum(r['boh'] for r in records.values()),
                cached_cap2=cap2, handoff_supported=bool(cap2 & 1),
                handoff_verified=False, slots=32)


def recipe(text, release):
    cmd = limine_config(release, PROFILE).split('cmdline: ')[1].splitlines()[0]
    require(re.findall(r'^cmdline: (.*)$', text, re.M) == [cmd], 'unrecognized RAM-only path')
    require(text.splitlines().count('storage: RAM-only mode; AHCI disabled') == 1,
            'missing RAM-only storage result')


def witnesses(ahci, slots):
    """Project synthetic hidden activity onto the two recorded port samples.

    issued_or_active is a per-port mask, not a slot bitmap. Model only
    whether the observer could distinguish a transient issue and completion.
    No descriptor or buffer is read. Addresses and engine states stay fixed.
    """
    samples = ahci['samples']
    require(ahci['rid'] == 0x400 and ahci['command'] == 6 and ahci['power'] == 0
            and ahci['pending'] == 0 and slots == 32, 'unexpected AHCI endpoint')
    require(len(samples) == 2 and all(
        all(s[k] == 1 for k in ('enabled', 'ports', 'start', 'fis', 'list_running', 'receive_running'))
        and s['issued_or_active'] == 0 for s in samples), 'not the quiet running profile')

    def project(events):
        issued = active = 0
        observations = []
        for op, slot in events:
            bit = 1 << slot
            if op == 'issue':
                issued |= bit
            elif op == 'accept':
                issued &= ~bit
                active |= bit
            elif op == 'complete':
                active &= ~bit
            else:
                observations.append(int(bool(issued | active)))
        return observations

    sample = [('sample', 0)]
    quiet = project(sample + sample)
    for slot in range(slots):
        start = [('issue', slot), ('accept', slot)]
        end = [('complete', slot)]
        require(project(sample + start + end + sample) == quiet, 'unexpected observability')
        require(project(sample + start + sample + end) == [0, 1], 'missed positive control')
    return dict(indistinguishable_slot_traces=slots, detectable_controls=slots,
                observed_port_masks=quiet, firmware_activity="unknown",
                continuous_exclusion_verified=False)


def investigate(folder, release, cached, rows):
    parent = simulate(folder, release)
    text = receipt(folder, release)
    recipe(text, release)
    linux = linux_history(rows, cached)
    ahci = inventory(text, release, require_pins=True)['audit']['inherited']['ahci']
    return dict(session=folder.name, release=release, linux=linux,
                native_ram_only=True, native_cap2_observed=False,
                sampling_model=witnesses(ahci, linux['slots']),
                observation=parent['observation']['outcome'],
                firmware_exclusion_verified=False, native_transition_allowed=False,
                native_retirement_allowed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--release', required=True)
    parser.add_argument('--cached', required=True, type=Path)
    parser.add_argument('--journal', required=True, type=Path)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    result = investigate(args.session, args.release, json.loads(args.cached.read_text()),
                         map(json.loads, args.journal.read_text().splitlines()))
    print(json.dumps(result, indent=2))
