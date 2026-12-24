"""Read only the fixed i915 display cache capabilities on the Ubuntu Pro."""
import ctypes
import fcntl
import json
import os
from pathlib import Path
import platform
import stat
import struct


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def query():
    require(platform.system() == 'Linux' and platform.machine() == 'x86_64'
            and struct.calcsize('@iP') == 16, 'requires Linux x86-64 i915 UAPI')
    model = Path('/sys/class/dmi/id/product_name').read_text().strip()
    require(model == 'MacBookPro12,1', 'unexpected model')
    device = Path('/sys/bus/pci/devices/0000:00:02.0')
    ids = [int((device/key).read_text(), 0)
           for key in ('vendor', 'device', 'subsystem_vendor', 'subsystem_device')]
    require(ids == [0x8086, 0x162b, 0x106b, 0x013f] and
            (device/'driver').resolve().name == 'i915', 'unexpected PCI endpoint or driver')
    nodes = list((device/'drm').glob('renderD[0-9]*'))
    require(len(nodes) == 1, 'expected one i915 render node')
    node = nodes[0]
    fd = os.open('/dev/dri/'+node.name, os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW)
    try:
        info = os.fstat(fd)
        major, minor = map(int, (node/'dev').read_text().split(':'))
        require(stat.S_ISCHR(info.st_mode) and info.st_rdev == os.makedev(major, minor),
                'render node changed')
        values = {}
        # DRM_IOWR(DRM_COMMAND_BASE + 0x06, drm_i915_getparam_t)
        for name, key in [('chipset', 4), ('has_llc', 17), ('has_wt', 27)]:
            result = ctypes.c_int(-1)
            arg = bytearray(struct.pack('@iP', key, ctypes.addressof(result)))
            require(fcntl.ioctl(fd, 0xc0106446, arg) == 0, 'i915 GETPARAM failed')
            values[name] = result.value
        require(values['chipset'] == ids[1] and values['has_llc'] in (0, 1) and
                values['has_wt'] in (0, 1), 'unexpected i915 reply')
        return dict(model=model, kernel=platform.release(), driver='i915', **values)
    finally:
        os.close(fd)


if __name__ == '__main__':
    print(json.dumps(query(), indent=2))
