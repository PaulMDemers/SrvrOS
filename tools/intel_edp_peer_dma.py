"""Exact receipt for the Air's pre-driver peer remapping trial."""
import re

from intel_gt_bootstrap import fields


PROFILE = 'intel-edp-peer-dma-v1'
VERSION = 1
ROW = 'intel-peer-boot:'
HEX = ('stopped', 'root', 'table', 'before', 'after', 'xhci_cmd', 'xhci_status', 'xhci_legacy')
KEYS = ('v stage complete retained acquired released pci_state pci_writes stopped remap_state remap_stage '
        'remap_writes proof_checks root table begin end before after xhci_cmd xhci_status xhci_legacy '
        'alias_reason ggtt_writes').split()


def recipe(command):
    match = re.fullmatch(
        r'srvros.storage=ram srvros.workspace-volume=([0-9a-f]{8}) '
        r'srvros.desktop-release=([0-9a-f]{16}) srvros.capture=intel-display '
        r'srvros.intel-backing=read-only srvros.intel-cache=read-only '
        r'srvros.intel-edp-baseline=on srvros.intel-edp-handoff=peer-dma srvros.capture-failure=reboot', command)
    if not match:
        raise ValueError('Invalid pre-driver peer DMA recipe')
    return dict(volume=match[1], release=match[2])


def result(text, *, native=True):
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith(ROW + ' v=')]
    if len(rows) != 1:
        raise ValueError('Missing or duplicate peer DMA boot receipt')
    report = fields(rows[0], ROW, KEYS, HEX, versions=(VERSION,))
    complete, retained = bool(report['complete']), bool(report['retained'])
    stage = report['stage']
    expected_checks = report['stopped'].bit_count()
    if (stage not in range(1, 11) or report['pci_state'] > 5 or report['remap_state'] > 5
            or report['remap_stage'] > 7 or report['pci_writes'] > 48 or report['remap_writes'] > 13
            or report['proof_checks'] > 26 or report['stopped'] & ~0x03fffffc
            or any(report[k] > 1 for k in ('complete', 'retained', 'acquired', 'released'))
            or report['released'] > report['acquired'] or (retained and report['released'])
            or report['ggtt_writes'] or report['end'] and report['end'] < report['begin']
            or report['pci_writes'] and stage < 6 or report['remap_writes'] and stage < 7
            or complete != (stage == 10 and not retained)):
        raise ValueError('Invalid pre-driver peer DMA lifetime')
    if complete and (not native or not report['released'] or report['remap_writes'] != 13
                     or report['pci_state'] != 3 or report['remap_state'] != 3 or report['remap_stage'] != 5
                     or report['pci_writes'] != 2 * expected_checks or report['proof_checks'] != expected_checks + 2
                     or not 0 < report['begin'] < report['end'] <= report['begin'] + 100_000
                     or not report['before'] or report['before'] != report['after'] or report['alias_reason']
                     or report['xhci_cmd'] & 3 or report['xhci_status'] & 0x801 != 1
                     or report['xhci_legacy'] & (1 << 16)
                     or not all(0 < report[k] < 1 << 32 and not report[k] & 4095 for k in ('root', 'table'))
                     or report['root'] == report['table']):
        raise ValueError('Peer DMA boot lacks full restoration evidence')
    if not native and (stage != 1 or any(report[k] for k in KEYS if k not in ('v', 'stage'))):
        raise ValueError('Emulation must refuse before pre-driver ownership')
    marker = 'laptop-capture: completed=' + ('yes' if complete else 'NO')
    if [line for line in lines if line.startswith('laptop-capture: completed=')] != [marker]:
        raise ValueError('Peer control and capture completion differ')
    return dict(version=VERSION, complete=complete, diagnostic_complete=complete, native_complete=False,
                retained=retained, peer_boot=report)


def checkpoint(pre, terminal, native=False):
    checkpoint_prefixes = ('laptop-capture: boot options=', 'intel-display-', 'intel-backing-',
                           'intel-cache-', ROW + ' v=')
    before = [line for line in pre.splitlines() if line.startswith(checkpoint_prefixes)]
    after = [line for line in terminal.splitlines() if line.startswith(checkpoint_prefixes)]
    commands = [line.split('=', 1)[1] for line in before if line.startswith(checkpoint_prefixes[0])]
    if before != after or len(commands) != 1 or not any(line.startswith(ROW + ' v=') for line in before):
        raise ValueError('Pre-driver peer DMA checkpoint changed')
    recipe(commands[0])
    result(terminal, native=native)
    return True
