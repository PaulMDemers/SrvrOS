"""Receipt for the isolated Pipe A round trip on existing framebuffer aliases."""
import re

PROFILE = "intel-edp-alias-flip-v1"
ROW = "intel-edp-alias-flip: v="
ADMISSION = "intel-edp-alias-admission: v="
ADMISSION_FIELDS = "check index observed guard_reason conflict_va conflict_pa conflict_bytes link_reason".split()
ADMISSION_CHECKS = ("none", "geometry", "owner", "backing", "wells", "fences", "interval", "ram",
                    "cache", "guard", "mmio-cache", "mmio-va", "mmio-map", "mmio-pin", "pipe-pin", "vector")
FIELDS = ("stage trial complete retained vectors pages base first_pte maps forward back "
          "start_frame next_frame back_start back_frame start_crc next_crc back_crc "
          "restored pte_writes pixel_writes authority").split()


def recipe(command):
    match = re.fullmatch(
        r"srvros.storage=ram srvros.workspace-volume=([0-9a-f]{8}) "
        r"srvros.desktop-release=([0-9a-f]{16}) srvros.capture=intel-display "
        r"srvros.intel-backing=read-only srvros.intel-cache=read-only "
        r"srvros.intel-edp-baseline=on srvros.intel-edp-handoff=flip srvros.capture-failure=reboot", command)
    if not match:
        raise ValueError("Invalid alias flip recipe")
    return dict(volume=match[1], release=match[2])


def result(text, *, native=True):
    lines = [line for line in text.splitlines() if line.startswith(ROW)]
    pattern = ROW + "1 " + " ".join(f"{key}=([0-9]+|0x[0-9a-f]+)" for key in FIELDS)
    match = re.fullmatch(pattern, lines[0]) if len(lines) == 1 else None
    if not match:
        raise ValueError("Missing or malformed alias flip receipt")
    r = {key: int(value, 0) for key, value in zip(FIELDS, match.groups())}
    if (r['base'] != 0x10000000 or r['pages'] != 1484 or not 1 <= r['stage'] <= 7 or r['trial'] > 5
            or any(r[k] not in (0, 1) for k in ('complete', 'retained', 'forward', 'back', 'restored'))
            or any(r[k] for k in ('pte_writes', 'pixel_writes', 'authority')) or r['maps'] > 3
            or (r['maps'] and not r['retained']) or (r['back'] and not r['forward'])
            or (r['restored'] and not r['back']) or (r['forward'] and not r['restored'] and not r['retained'])):
        raise ValueError("Invalid alias flip lifetime")

    def advanced(first, last):
        return 1 <= ((r[last] - r[first]) & 0xffffffff) <= 8

    if r['complete'] and not (native and r['stage'] == 7 and r['trial'] == 5 and r['vectors'] == 7 and
         not r['retained'] and r['forward'] and r['back'] and r['restored'] and
         r['first_pte'] == 0x8c001001 and advanced('start_frame', 'next_frame') and
         advanced('back_start', 'back_frame') and 0 < r['start_crc'] < 0xffffffff and
         0 < r['next_crc'] < 0xffffffff and r['start_crc'] == r['back_crc'] != r['next_crc']):
        raise ValueError("Alias flip completion lacks live latch and return evidence")
    if not native and (r['stage'] != 1 or r['trial'] or r['retained'] or r['forward'] or r['back']):
        raise ValueError("Emulated hardware must refuse before alias acquisition")
    complete = bool(r['complete'])
    marker = 'laptop-capture: completed=' + ('yes' if complete else 'NO')
    if [line for line in text.splitlines() if line.startswith('laptop-capture: completed=')] != [marker]:
        raise ValueError("Kernel completion disagrees with alias flip receipt")
    parsed = dict(complete=complete, diagnostic_complete=complete, native_complete=False,
                  retained=bool(r['retained']), alias_flip=r)
    admission = [line for line in text.splitlines() if line.startswith(ADMISSION)]
    if admission:
        pattern = ADMISSION + "1 " + " ".join(f"{key}=([0-9]+|0x[0-9a-f]+)" for key in ADMISSION_FIELDS)
        match = re.fullmatch(pattern, admission[0]) if len(admission) == 1 else None
        if not match:
            raise ValueError("Malformed alias flip admission receipt")
        checks = {key: int(value, 0) for key, value in zip(ADMISSION_FIELDS, match.groups())}
        if (checks['check'] >= len(ADMISSION_CHECKS) or checks['index'] >= r['pages'] or
                ((complete or not native) and any(checks.values()))):
            raise ValueError("Invalid alias flip admission receipt")
        checks['check_name'] = ADMISSION_CHECKS[checks['check']]
        parsed['admission'] = checks
    return parsed


def checkpoint(pre, terminal, native=False):
    boot = 'laptop-capture: boot options='
    before = [line[len(boot):] for line in pre.splitlines() if line.startswith(boot)]
    after = [line[len(boot):] for line in terminal.splitlines() if line.startswith(boot)]
    if len(before) != 1 or before != after or any(line.startswith((ROW, ADMISSION)) for line in pre.splitlines()):
        raise ValueError("Invalid alias flip checkpoint")
    recipe(before[0])
    prefixes = ('intel-display-', 'intel-backing-', 'intel-cache-')
    snapshot = [line for line in pre.splitlines() if line.startswith(prefixes)]
    if not snapshot or snapshot != [line for line in terminal.splitlines() if line.startswith(prefixes)]:
        raise ValueError("Alias flip changed its saved preflight")
    result(terminal, native=native)
    return True
