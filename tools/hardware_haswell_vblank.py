"""Read the isolated Air6,1 Pipe A timing receipt."""

import re


def gap_result(line, phase, start, end, polls, discarded, gap):
    row = re.fullmatch(
        r"hsw-vblank-gap: phase=([0-2]) begin=(\d+) end=(\d+) between_us=(\d+) last_read_us=(\d+) "
        r"max_read_us=(\d+) skipped=(\d+) frames=(\d+),(\d+) ticks=(\d+) switches=(\d+) "
        r"preemptions=(\d+) smi_valid=([01]) pass_smis=(\d+) kept=(\d+) dropped=(\d+)", line)
    if not row or int(row[1]) != phase:
        return None
    first, last, between, read, peak, skipped, frame0, frame1, ticks, switches, preemptions, smi_valid, smi, kept, dropped = map(
        int, row.groups()[1:])
    if (last - first != gap or (gap and not start <= first < last <= end) or
            (not gap and any((first, last, frame0, frame1, ticks, switches, preemptions))) or
            between + read > gap or read > peak or skipped > discarded or
            max(frame0, frame1, smi) > 0xffffffff or (not smi_valid and smi) or kept + dropped > polls):
        return None
    return dict(begin_us=first, end_us=last, between_us=between, last_read_us=read, max_read_us=peak,
                skipped=skipped, frames=[frame0, frame1], ticks=ticks, switches=switches, preemptions=preemptions,
                pass_smis=smi if smi_valid else None, preserved_frame_edges=kept, discarded_frame_edges=dropped)


def vblank_result(text):
    """Validate a complete timing result or retain a bounded refusal/incomplete result."""
    lines = text.splitlines()
    headers = [line for line in lines if line.startswith("hsw-vblank: ")]
    if len(headers) != 1:
        return None
    header = re.fullmatch(
        r"hsw-vblank: v=([12]) state=(ready|refused) total_word=0x([0-9a-f]{16}) "
        r"blank_word=0x([0-9a-f]{16}) ddi=0x([0-9a-f]{16}) stores=0 ggtt_reads=0", headers[0])
    if header is None:
        return None
    passes = [line for line in lines if line.startswith("hsw-vblank-pass: ")]
    gaps = [line for line in lines if line.startswith("hsw-vblank-gap: ")]
    wakes = [line for line in lines if line.startswith("hsw-vblank-wake: ")]
    desktop = [line for line in lines if line.startswith("hsw-vblank-desktop: ")]
    complete = lines.count("laptop-capture: completed=yes") == 1
    if header[2] == "refused":
        return {"status": "REFUSED"} if not (passes or gaps or wakes or desktop or complete) else None
    if len(gaps) != (len(passes) if header[1] == "2" else 0):
        return None

    total, blank, ddi = (int(value, 16) for value in header.groups()[2:])
    blank_start, blank_end = (blank & 0xffff) + 1, (blank >> 16) + 1
    vtotal = (total >> 16) + 1
    if (total & 0xffff != 767 or not 768 <= blank_start < blank_end <= vtotal <= 1024 or
            not 0x80000000 <= ddi < 0xffffffff or (ddi >> 12) & 7 not in (0, 4)):
        return None
    rows = []
    for phase, line in enumerate(passes):
        row = re.fullmatch(
            r"hsw-vblank-pass: phase=([0-2]) state=(observed|incomplete) begin=(\d+) end=(\d+) "
            r"polls=(\d+) discarded=(\d+) gap_us=(\d+) period=(\d+),(\d+),(\d+) blank=(\d+),(\d+),(\d+)", line)
        if not row or int(row[1]) != phase:
            return None
        start, end, polls, discarded, gap, periods, pmin, pmax, blanks, bmin, bmax = map(int, row.groups()[2:])
        bounded = 0 < end - start <= 100000 and 0 <= discarded <= polls <= 65536 and gap <= end - start
        if row[2] == "observed" and not (bounded and periods >= 3 and blanks >= 3 and
                                       0 < bmin <= bmax < pmin <= pmax <= end - start):
            return None
        rows.append(dict(phase=phase, observed=row[2]=="observed", elapsed_us=end-start, polls=polls,
                         discarded=discarded, gap_us=gap, period_us=[pmin,pmax], blank_us=[bmin,bmax]))
        if gaps:
            trace = gap_result(gaps[phase], phase, start, end, polls, discarded, gap)
            if trace is None:
                return None
            rows[-1]["gap_trace"] = trace
    wake_rows = []
    for phase, line in enumerate(wakes):
        row = re.fullmatch(r"hsw-vblank-wake: phase=([0-2]) samples=(\d+) missed=(\d+) min_us=(\d+) max_us=(\d+)", line)
        if not row or int(row[1]) != phase:
            return None
        samples, missed, low, high = (int(value) for value in row.groups()[1:])
        if samples+missed > 8 or low > high or (not samples and (low or high)):
            return None
        wake_rows.append(dict(phase=phase, samples=samples, missed=missed, delay_us=[low,high]))
    workload = None
    if desktop:
        match = re.fullmatch(r"hsw-vblank-desktop: state=(exited|incomplete|spawn-failed) active=([0-2]) status=(\d+)", desktop[0])
        if len(desktop) != 1 or not match:
            return None
        workload = dict(state=match[1], active=int(match[2]), exit_status=int(match[3]))
    if complete:
        frames = [re.fullmatch(r"deskd: exited frames=(\d+) fb_bytes=(\d+)", line) for line in lines]
        if (workload != dict(state="exited", active=2, exit_status=0) or len(rows) != 3 or len(wake_rows) != 3 or
                not all(row["observed"] for row in rows) or
                not all(wake["samples"] and wake["samples"] + wake["missed"] == 8 for wake in wake_rows) or
                not any(frame and int(frame[1]) > 1 and int(frame[2]) for frame in frames)):
            return None
    return dict(status="OBSERVED" if complete else "INCOMPLETE", total=vtotal, blank_lines=[blank_start,blank_end],
                passes=rows, wakes=wake_rows, workload=workload)
