"""Review exported Ubuntu captures offline. Never install or learn native pins."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from hardware_haswell_firmware import IDENTITY as AIR61, PIN as AIR61_PIN
from pro112_binding import IDENTITY as PRO112, PIN as PRO112_PIN

# Known Air6,2 inventory is enough to identify a candidate only.
PROFILES = {
    'MacBookAir6,1': ('Mac-35C1E88140C3E6CF', AIR61, 69, AIR61_PIN),
    'MacBookAir6,2': ('Mac-7DF21CB3ED6977E5', (AIR61[0], AIR61[1], 0x011b106b, *AIR61[3:]), 69, None),
    'MacBookPro11,2': ('Mac-3CBD00234E554E41', PRO112, 70, PRO112_PIN),
}


def review(model, topology, cpu, dmar):
    board, expected, cpu_model, pin = PROFILES[model]
    identity = topology['board']
    if (identity['board_vendor'], identity['board_name'], identity['board_version']) != ('Apple Inc.', board, model):
        raise ValueError('board mismatch')
    if (cpu['vendor_id'], int(cpu['cpu family']), int(cpu['model']), int(cpu['stepping'])) != ('GenuineIntel', 6, cpu_model, 1):
        raise ValueError('CPU mismatch')
    if not {'msr', 'mtrr', 'pat'} <= set(cpu['flags'].split()):
        raise ValueError('cache features')

    def device(slot):
        row, = [p['properties'] for p in topology['pci'] if p['address'] == '0000:00:' + slot]
        return {k: int(row[k], 16) for k in ('device', 'vendor', 'class', 'revision',
                                             'subsystem_device', 'subsystem_vendor')}

    def pci_id(row):
        return row['device'] << 16 | row['vendor']

    gpu = device('02.0')
    observed = (pci_id(gpu), gpu['class'] << 8 | gpu['revision'],
                gpu['subsystem_device'] << 16 | gpu['subsystem_vendor'],
                pci_id(device('00.0')), pci_id(device('1f.0')))
    if observed != expected:
        raise ValueError('PCI tuple mismatch')
    if (len(dmar) != 136 or dmar[:9] != b'DMAR\x88\0\0\0\1' or sum(dmar) % 256 or
            dmar[10:19] != b'APPLE HSW' or dmar[36:48] != bytes([38, 1]) + bytes(10)):
        raise ValueError('unexpected DMAR header')
    endpoint = bytes([1, 8, 0, 0, 0, 0, 2, 0])
    if (struct.unpack_from('<HHHHQ', dmar, 48) != (0, 24, 0, 0, 0xfed90000) or
            struct.unpack_from('<HHHHQ', dmar, 72) != (0, 32, 1, 0, 0xfed91000) or
            dmar[64:72] != endpoint or dmar[128:] != endpoint):
        raise ValueError('unexpected graphics scope or remapping unit')
    kind, length, flags, segment, start, last = struct.unpack_from('<HHHHQQ', dmar, 104)
    if ((kind, length, flags, segment) != (1, 32, 0, 0) or
            not 0 < start <= last < 1 << 39 or start % 4096 or (last + 1) % 4096):
        raise ValueError('unexpected GPU reserved region')
    digest = hashlib.sha256(dmar).hexdigest()
    if pin and digest != pin:
        raise ValueError('changed firmware pin')
    return dict(model=model, dmar_sha256=digest, known_pin=pin is not None,
                gpu_unit='0xfed90000', peer_unit='0xfed91000',
                gpu_reserved_half_open=[hex(start), hex(last + 1)],
                native_mapping_authorized=False, native_translation_observed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    root = parser.parse_args().capture
    result = review((root/'dmi/product_name').read_text().strip(),
                    json.loads((root/'machine-topology.json').read_text()),
                    json.loads((root/'device-details.json').read_text())['boot_cpu'],
                    (root/'acpi/DMAR.dat').read_bytes())
    print(json.dumps(result, indent=2))
