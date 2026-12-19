"""Air7,1 read-only RC6 and PCIe latency snapshots paired with package evidence."""
import re
from cpu_capture_format import capture_input
from hardware_platform import latency_decode


def limits(raw):
    return dict(snoop_ns=latency_decode(raw & 65535), nosnoop_ns=latency_decode(raw >> 16))


@capture_input
def platform_result(text, package):
    if not package or package.get("status") != "PASS":
        return None

    def rows(prefix, pattern):
        for line in text.splitlines():
            if line.startswith(prefix):
                m = re.fullmatch(prefix + " " + pattern, line)
                if not m:
                    raise ValueError
                values = tuple(map(int, m.groups()))
                if max(values) >= 2**64:
                    raise ValueError
                yield values

    try:
        (count, links), = rows("air71-platform:", r"v=1 fault=0 points=(\d+) links=(\d+) writes=0 forcewake=0 completed=yes")
        if not 3 <= count <= 26 or not 1 <= links <= 8:
            return None
        devices = {v['bdf']: v for v in package['devices']}
        for bdf, ident in ((0, 0x16048086), (16, 0x16268086), (248, 0x9cc38086)):
            if devices[bdf]['start']['id'] != ident:
                return None
        seen = set()
        registers = {}
        for bdf, a, b, off, last, first, final in rows("air71-ltr:", r"bdf=(\d+) state=(\d+),(\d+) offset=(\d+),(\d+) raw=(\d+),(\d+)"):
            if bdf in seen or bdf not in devices or a != b or off != last or max(first, final) >= 0xffffffff:
                return None
            seen.add(bdf)
            if a == 2 and not (off or first or final):
                continue
            dev = devices[bdf]
            if a != 1 or not 0x100 <= off <= 0xff8 or off & 3 or not dev['start']['flags'] & 6:
                return None
            registers[bdf] = dict(offset=off, endpoints=[first, final], samples=[],
                                  enabled=[dev[k]['ltr_enabled'] for k in ('decoded_start','decoded_end')])
        if seen != devices.keys() or len(registers) != links:
            return None
        samples = [int(x) for x in re.findall(r'^cpu-load-power: power_state=.*? sample_us=(\d+) ', text, re.M)]
        if len(samples) != count-2 or samples != sorted(set(samples)) or not samples[0]:
            return None
        points = []
        expected = [0, *samples, 0]
        for i, sample, begin, end, status, rc6 in rows("air71-rc6:", r"i=(\d+) sample=(\d+) us=(\d+),(\d+) status=(\d+) rc6=(\d+)"):
            if i != len(points) or i >= count or sample != expected[i] or not 0 < begin <= end or sample > begin:
                return None
            if max(status, rc6) >= 0xffffffff or (points and points[-1]['end'] >= begin):
                return None
            points.append(dict(begin=begin, end=end, sample=sample, status=status, rc6=rc6))
        if len(points) != count:
            return None
        t0,t1 = package['snapshot_us']
        if not t0 <= points[0]['begin'] < points[-2]['end'] < t1 <= points[-1]['begin']:
            return None
        for i, bdf, raw in rows("air71-limit:", r"i=(\d+) bdf=(\d+) raw=(\d+)"):
            values = registers[bdf]['samples']
            if i != len(values) or raw >= 0xffffffff:
                return None
            values.append(raw)
        for reg in registers.values():
            values = reg['samples']
            if len(values) != count:
                return None
            reg['decoded'] = {str(x): limits(x) for x in sorted(set(values + reg['endpoints']))}
            reg['changed'] = len(reg['decoded']) > 1
        # Broadwell i915 nominal units. Retain clock discrepancies, never clamp.
        elapsed = (points[-1]['end'] - points[0]['begin']) * 1000
        if elapsed >= (1 << 32) * 1280:
            return None
        deltas = [((b['rc6'] - a['rc6']) & 0xffffffff) * 1280 for a,b in zip(points,points[1:])]
        total = sum(deltas)
        plausible = total <= elapsed + 1280 and all(
            ns <= (b['end'] - a['begin']) * 1000 + 1280 for a,b,ns in zip(points,points[1:],deltas))
        return dict(status='OBSERVED', points=points, rc6_nominal_ns=total, interval_ns=deltas,
                    elapsed_upper_ns=elapsed, within_clock_bounds=plausible,
                    rc6_basis_points=total*10000//elapsed if plausible else None,
                    latency={str(k):v for k,v in registers.items()},
                    scope='Workload snapshots of configured maxima. Actual LTR messages and platform permission unknown.')
    except (KeyError, ValueError, OverflowError, IndexError):
        return None
