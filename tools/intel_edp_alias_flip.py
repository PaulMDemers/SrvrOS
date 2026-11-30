"""Receipt for the isolated Pipe A round trip on existing framebuffer aliases."""
import re

PROFILE = "intel-edp-alias-flip-v1"
CURRENT_VERSION = 3
ROW = "intel-edp-alias-flip: v="
ADMISSION = "intel-edp-alias-admission: v="
SERIES = "intel-edp-alias-series: v="
ROUND = "intel-edp-alias-round: v="
ADMISSION_FIELDS = "check index observed guard_reason conflict_va conflict_pa conflict_bytes link_reason".split()
ADMISSION_CHECKS = ("none", "geometry", "owner", "backing", "wells", "fences", "interval", "ram",
                    "cache", "guard", "mmio-cache", "mmio-va", "mmio-map", "mmio-pin", "pipe-pin", "vector",
                    "mmio-resource")
FIELDS = ("stage trial complete retained vectors pages base first_pte maps forward back "
          "start_frame next_frame back_start back_frame start_crc next_crc back_crc "
          "restored pte_writes pixel_writes authority").split()
ROUND_FIELDS = ("n begin end trial vectors passed forward back start_frame next_frame back_start back_frame "
                "start_crc next_crc back_crc restored").split()


def recipe(command):
    match = re.fullmatch(
        r"srvros.storage=ram srvros.workspace-volume=([0-9a-f]{8}) "
        r"srvros.desktop-release=([0-9a-f]{16}) srvros.capture=intel-display "
        r"srvros.intel-backing=read-only srvros.intel-cache=read-only "
        r"srvros.intel-edp-baseline=on srvros.intel-edp-handoff=flip srvros.capture-failure=reboot", command)
    if not match:
        raise ValueError("Invalid alias flip recipe")
    return dict(volume=match[1], release=match[2])


def row_values(prefix, field_names, line, version_pattern='1'):
    pattern = re.escape(prefix) + f'({version_pattern}) ' + ' '.join(
        f'{key}=([0-9]+|0x[0-9a-f]+)' for key in field_names)
    match = re.fullmatch(pattern, line)
    if not match:
        raise ValueError("Missing or malformed alias flip receipt")
    return int(match[1]), dict(zip(field_names, (int(value, 0) for value in match.groups()[1:])))


def verified_pair(row):
    return (row['trial'] == 5 and row['forward'] == row['back'] == row['restored'] == 1 and
            all(1 <= ((row[end] - row[start]) & 0xffffffff) <= 8 for start, end in
                (('start_frame', 'next_frame'), ('back_start', 'back_frame'))) and
            0 < row['start_crc'] < 0xffffffff and 0 < row['next_crc'] < 0xffffffff and
            row['start_crc'] == row['back_crc'] != row['next_crc'])


def verify_series(lines, summary):
    series = [line for line in lines if line.startswith(SERIES)]
    if len(series) != 1:
        raise ValueError('Missing or duplicate alias flip series')
    _, s = row_values(SERIES, ('target', 'started', 'completed'), series[0])
    target, started, completed = (s[k] for k in ('target', 'started', 'completed'))
    rounds = [row_values(ROUND, ROUND_FIELDS, line)[1] for line in lines if line.startswith(ROUND)]
    if (target != 4 or not 0 <= completed <= started <= target or started - completed > 1 or
            len(rounds) != started or bool(started) != (summary['stage'] == 7) or
            bool(summary['complete']) != (completed == target and not summary['retained'])):
        raise ValueError('Invalid alias flip series lifetime')
    prior_end = 0
    for index, row in enumerate(rounds):
        if (row['n'] != index or row['passed'] != int(index < completed) or row['trial'] > 5 or
                row['vectors'] > 6 or any(row[k] not in (0, 1) for k in ('forward', 'back', 'restored')) or
                row['back'] > row['forward'] or row['restored'] > row['back']):
            raise ValueError('Invalid alias flip round')
        if row['passed'] and (not 0 < row['begin'] < row['end'] or row['begin'] < prior_end or
                row['vectors'] != 6 or not verified_pair(row) or
                any(row[k] != rounds[0][k] for k in ('start_crc', 'next_crc'))):
            raise ValueError('Alias flip round lacks fresh latch and CRC evidence')
        prior_end = row['end']
    if rounds:
        last = rounds[-1]
        if (summary['vectors'] != 1 + sum(row['vectors'] for row in rounds) or
                any(summary[key] != last[key] for key in ROUND_FIELDS[3:] if key not in ('vectors', 'passed'))):
            raise ValueError('Alias flip series disagrees with its final round')
    elif summary['vectors'] > 1:
        raise ValueError('Alias flip series reported vectors before entry')
    return dict(**s, rounds=rounds)


def result(text, *, native=True):
    transcript = text.splitlines()
    lines = [line for line in transcript if line.startswith(ROW)]
    if len(lines) != 1:
        raise ValueError("Missing or duplicate alias flip receipt")
    version, r = row_values(ROW, FIELDS, lines[0], '[123]')
    expected_base = 0xffa00000 if version == 3 else 0x10000000
    if (r['base'] != expected_base or r['pages'] != 1484 or not 1 <= r['stage'] <= 7 or r['trial'] > 5
            or any(r[k] not in (0, 1) for k in ('complete', 'retained', 'forward', 'back', 'restored'))
            or any(r[k] for k in ('pte_writes', 'pixel_writes', 'authority')) or r['maps'] > 3
            or (r['maps'] and not r['retained']) or (r['back'] and not r['forward'])
            or (r['restored'] and not r['back']) or (r['forward'] and not r['restored'] and not r['retained'])):
        raise ValueError("Invalid alias flip lifetime")

    if r['complete'] and not (native and r['stage'] == 7 and (version > 1 or r['vectors'] == 7) and
         not r['retained'] and r['first_pte'] == 0x8c001001 and verified_pair(r)):
        raise ValueError("Alias flip completion lacks live latch and return evidence")
    if not native and (r['stage'] != 1 or r['trial'] or r['retained'] or r['forward'] or r['back']):
        raise ValueError("Emulated hardware must refuse before alias acquisition")
    complete = bool(r['complete'])
    marker = 'laptop-capture: completed=' + ('yes' if complete else 'NO')
    if [line for line in text.splitlines() if line.startswith('laptop-capture: completed=')] != [marker]:
        raise ValueError("Kernel completion disagrees with alias flip receipt")
    parsed = dict(version=version, complete=complete, diagnostic_complete=complete, native_complete=False,
                  retained=bool(r['retained']), alias_flip=r)
    if version > 1:
        parsed['alias_flip_series'] = verify_series(transcript, r)
    elif any(line.startswith((SERIES, ROUND)) for line in transcript):
        raise ValueError('Alias flip series requires a version 2 or later receipt')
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
    if len(before) != 1 or before != after or any(line.startswith((ROW, ADMISSION, SERIES, ROUND)) for line in pre.splitlines()):
        raise ValueError("Invalid alias flip checkpoint")
    recipe(before[0])
    prefixes = ('intel-display-', 'intel-backing-', 'intel-cache-')
    snapshot = [line for line in pre.splitlines() if line.startswith(prefixes)]
    if not snapshot or snapshot != [line for line in terminal.splitlines() if line.startswith(prefixes)]:
        raise ValueError("Alias flip changed its saved preflight")
    result(terminal, native=native)
    return True
