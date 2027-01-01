"""Compare a Pro11,2 Home exit snapshot with a same-machine Linux observation."""
from linux_package_compare import compare
from pro112_cpu import records


def compare_package(log, linux):
    limits = records(log, 'pro112-pkg')
    if [r['phase'] for r in limits] != [0, 1]:
        raise ValueError('Expected CPU arm and first idle snapshots')
    devices = [{}, {}]
    for row in records(log, 'pro112-pci'):
        phase, bdf = row['phase'], row['bdf']
        if phase not in (0, 1) or not 0 <= bdf < 65536 or bdf in devices[phase]:
            raise ValueError('Invalid or duplicate native PCI address')
        devices[phase][bdf] = row
    for limit, rows in zip(limits, devices):
        if not 0 < limit['count'] == len(rows) <= 32:
            raise ValueError('Incomplete PCI snapshot')
    if devices[0].keys() != devices[1].keys():
        raise ValueError('Native PCI address set changed')
    valid, unavailable = [], []
    for bdf, a in devices[0].items():
        b = devices[1][bdf]
        if a['state'] != 1 or b['state'] != 1:
            unavailable.append(bdf)
        elif (a['id'], a['class']) != (b['id'], b['class']):
            raise ValueError('Native PCI identity changed')
        else:
            valid.append(dict(bdf=bdf, start=a, end=b))
    rows = [r for r in linux['devices'] if r['bdf'] not in unavailable]
    result = compare(dict(devices=valid), rows)
    result.update(unavailable_native=unavailable, native_limits=limits,
                  linux_limits=linux['limits'], linux_idle=linux['idle'])
    return result
