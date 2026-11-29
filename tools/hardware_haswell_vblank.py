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


def copy_load_result(text):
    """Decode completed desktop presentations from the scheduled copy workload."""
    rows = []
    for line in text.splitlines():
        if not line.startswith("hsw-copy-load: "):
            continue
        match = re.fullmatch(r"hsw-copy-load: frame=(\d+) begin=(\d+) end=(\d+) bytes=(\d+)", line)
        if not match:
            return None
        frame, begin, end, count = map(int, match.groups())
        if (frame != len(rows) + 1 or not 0 < begin <= end or count <= 0 or
                (rows and begin < rows[-1]["end_us"])):
            return None
        rows.append(dict(begin_us=begin, end_us=end, bytes=count))
    return rows


def present_result(text, *, attended=False):
    """Validate the native queued-damage result against both producers."""
    lines = text.splitlines()
    headers = [line for line in lines if line.startswith("hsw-present: ")]
    if len(headers) != 1:
        return None
    header = re.fullmatch(
        r"hsw-present: v=1 state=(ready|refused) limit_bytes=98304 display_stores=0 ggtt_reads=0 ggtt_stores=0",
        headers[0])
    if not header:
        return None
    keys = {
        "kernel": "calls refreshes deferred misses spans bytes peak_bytes peak_us late lost route retired",
        "ui": "scripted single multiple max_us pending bytes",
        "desktop": "exited status retired",
        "move": "spans refreshes drain_us",
        "pointer": "active motion wheel drag_moves",
        "trackpad": "found ready pointer gestures contacts motion scroll buttons errors overflow",
        "drag": "updates feedback_drains feedback_us feedback_refreshes priority_peak releases redraws redraw_us redraw_refreshes cancels",
    }
    reports = {}
    for name, names in keys.items():
        prefix = f"hsw-present-{name}: "
        rows = [line for line in lines if line.startswith(prefix)]
        if not rows:
            continue
        if name == "trackpad" and " drag=" in rows[0]:
            names = names.replace(" buttons ", " drag ")
        names = names.split()
        pattern = re.escape(prefix) + " ".join(rf"{key}=(\d{{1,20}})" for key in names)
        row = re.fullmatch(pattern, rows[0])
        if len(rows) != 1 or not row:
            return None
        reports[name] = dict(zip(names, map(int, row.groups())))
        if name == "trackpad" and "drag" in reports[name]:
            reports[name]["two_finger_drag"] = reports[name].pop("drag")

    visibility_rows = [line for line in lines if line.startswith("hsw-present-visibility: ")]
    visibility_ok = not attended
    if visibility_rows:
        row = re.fullmatch(r"hsw-present-visibility: state=(confirmed|timeout|cancelled|incomplete) "
                           r"ready_us=(\d{1,20}) ack_us=(\d{1,20}) workload_us=(\d{1,20})", visibility_rows[0])
        if len(visibility_rows) != 1 or not row:
            return None
        ready, ack, workload = map(int, row.groups()[1:])
        reports["visibility"] = dict(state=row[1], ready_us=ready, ack_us=ack, workload_us=workload)
        visibility_ok = (row[1] == "confirmed" and 0 < ready < ack < workload and
                         lines.count(f"hsw-present-card: ready_us={ready}") == 1)

    complete = lines.count("laptop-capture: completed=yes")
    if header[1] == "refused":
        return {"status": "REFUSED"} if not reports and not complete else None
    kernel, ui, desktop = (reports.get(name, {}) for name in ("kernel", "ui", "desktop"))
    move = reports.get("move")
    if move and move["refreshes"] and not (
            0 < move["spans"] <= 4608 and move["spans"] <= 96 * move["refreshes"] and
            0 < move["drain_us"] and ui and kernel and move["refreshes"] <= kernel["refreshes"]):
        return None
    pointer, trackpad = (reports.get(name, {}) for name in ("pointer", "trackpad"))
    if pointer or trackpad:
        reports["pointer_status"] = "INCOMPLETE"
        if (visibility_ok and pointer and trackpad and pointer["active"] == 1 and
                all(pointer[name] for name in ("motion", "wheel", "drag_moves")) and
                all(trackpad[name] == 1 for name in ("found", "ready", "pointer", "gestures")) and
                all(trackpad[name] for name in ("contacts", "motion", "scroll")) and trackpad.get("buttons", 0) >= 2 and
                not (trackpad["errors"] or trackpad["overflow"])):
            reports["pointer_status"] = "OBSERVED"
    drag = reports.get("drag")
    if drag:
        if (drag["feedback_drains"] > drag["updates"] or drag["redraws"] > drag["releases"] or
                drag["priority_peak"] > 4608 or
                bool(drag["feedback_drains"]) != bool(drag["feedback_us"] and drag["feedback_refreshes"]) or
                bool(drag["redraws"]) != bool(drag["redraw_us"] and drag["redraw_refreshes"])):
            return None
        reports["drag_status"] = ("OBSERVED" if drag["feedback_drains"] and drag["redraws"] else "INCOMPLETE")
        reports["feedback_within_two_refreshes"] = 0 < drag["feedback_refreshes"] <= 2
    if (complete == 1 and visibility_ok and kernel and ui and desktop == {"exited": 1, "status": 0, "retired": 1} and
            any(re.fullmatch(r"deskclient: scroll=-?\d+", line) for line in lines) and
            not (kernel["late"] or kernel["lost"] or ui["pending"]) and kernel["route"] == kernel["retired"] == 1 and
            0 < kernel["refreshes"] <= kernel["calls"] == kernel["refreshes"] + kernel["misses"] and
            kernel["misses"] <= kernel["deferred"] <= kernel["calls"] and
            kernel["refreshes"] <= kernel["spans"] <= 96 * kernel["refreshes"] and
            344 * kernel["spans"] <= kernel["bytes"] <= 1024 * kernel["spans"] and
            0 < kernel["peak_bytes"] <= 98304 and 0 < kernel["peak_us"] <= 500 and
            kernel["bytes"] == ui["bytes"] >= 2 * 1366 * 768 * 4 and
            ui["scripted"] == 4 and ui["single"] and ui["multiple"] and ui["max_us"] > 0 and
            ui["single"] + 2 * ui["multiple"] <= kernel["refreshes"]):
        return dict(status="OBSERVED", **reports)
    return dict(status="INCOMPLETE", **reports)


def copy_result(text):
    """Validate loaded Pipe A copy passes, preserving incomplete evidence."""
    lines = text.splitlines()
    header = [line for line in lines if line.startswith("hsw-copy: ")]
    if len(header) != 1:
        return None
    match = re.fullmatch(
        r"hsw-copy: v=([12]) state=(ready|refused) width=256 height=16 y=752 budget_us=500 "
        r"display_stores=0 ggtt_reads=0 ggtt_stores=0", header[0])
    if not match:
        match = re.fullmatch(
            r"hsw-copy: v=(3) state=(ready|refused) width=256 max_rows=96 step_rows=16 bottom=768 "
            r"budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0", header[0])
    if not match:
        match = re.fullmatch(
            r"hsw-copy: v=(4) state=(ready|refused) width=256 first_rows=80 max_rows=96 step_rows=16 bottom=768 "
            r"engine=rep-movsl budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0", header[0])
    if not match:
        match = re.fullmatch(
            r"hsw-copy: v=(5) state=(ready|refused) width=256 first_rows=96 max_rows=96 step_rows=16 bottom=768 "
            r"engine=rep-movsl clock=pm-three-samples budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0",
            header[0])
    if not match:
        match = re.fullmatch(
            r"hsw-copy: v=(6) state=(ready|refused) width=256 first_rows=96 max_rows=96 step_rows=16 bottom=768 "
            r"engine=rep-movsl clock=pm-shared-brackets budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0",
            header[0])
    if not match:
        match = re.fullmatch(
            r"hsw-copy: v=(7) state=(ready|refused) width=256 first_rows=112 max_rows=128 step_rows=16 bottom=768 "
            r"engine=rep-movsl clock=pm-shared-brackets budget_us=500 display_stores=0 ggtt_reads=0 ggtt_stores=0",
            header[0])
    if not match:
        return None
    version, state = int(match[1]), match[2]
    series = version >= 3
    max_passes = {3: 12, 4: 4, 7: 4}.get(version, 2)
    first_bytes = {4: 80 * 1024, 5: 96 * 1024, 6: 96 * 1024, 7: 112 * 1024}.get(version, 16 * 1024)
    passes = [line for line in lines if line.startswith("hsw-copy-pass: ")]
    bursts = [line for line in lines if line.startswith("hsw-copy-burst: ")]
    overlaps = [line for line in lines if line.startswith("hsw-copy-overlap: ")]
    limits = [line for line in lines if line.startswith("hsw-copy-limit: ")]
    loads = copy_load_result(text)
    desktop = [line for line in lines if line.startswith("hsw-vblank-desktop: ")]
    completion = lines.count("laptop-capture: completed=yes")
    if (loads is None or completion > 1 or len(passes) > max_passes or len(desktop) > 1 or
            len(limits) > int(series)):
        return None
    if state == "refused":
        return {"status": "REFUSED"} if not (passes or bursts or overlaps or limits or loads or desktop or completion) else None
    if len(overlaps) != (len(passes) if version >= 2 else 0):
        return None

    end_frame = [re.fullmatch(r"deskd: exited frames=(\d+) fb_bytes=(\d+)", line) for line in lines]
    exits = [row for row in end_frame if row]
    rows = []
    for phase, line in enumerate(passes, 1):
        row = re.fullmatch(
            r"hsw-copy-pass: phase=(\d+) reason=(none|coverage|deadline|mode-or-owner|partial-or-late|load-timeout|row-budget) "
            r"begin=(\d+) end=(\d+) polls=(\d+) attempts=(\d+) copies=(\d+)", line)
        if not row or int(row[1]) != phase:
            return None
        begin, end, polls, attempts, copies = map(int, row.groups()[2:])
        if not 0 <= copies <= attempts <= polls + 1 <= 65537 or copies > 3:
            return None
        if row[2] == "none" and not (0 < begin < end <= begin + 100000 and polls and copies == 3):
            return None
        if series and row[2] != "none" and phase != len(passes):
            return None
        if row[2] == "row-budget" and not (series and phase == len(passes) and limits and
                                             0 < begin < end <= begin + 100000 and copies < 3 and attempts > copies):
            return None
        overlap = sum(load["begin_us"] <= end and load["end_us"] >= begin for load in loads)
        rows.append(dict(phase=phase, reason=row[2], begin_us=begin, end_us=end, polls=polls,
                         attempts=attempts, copies=copies, desktop_frames=overlap, bursts=[]))
        if series:
            rows[-1]["target_bytes"] = first_bytes + 16384 * ((phase - 1) // 2)

    for line in bursts:
        burst = re.fullmatch(
            r"hsw-copy-burst: phase=(\d+) index=([0-2]) rows=(\d+) edge=(\d+) start=(\d+) end=(\d+) "
            r"frames=(\d+),(\d+) lines=(\d+),(\d+)", line)
        if not burst:
            return None
        phase, index, count, edge, start, end, frame0, frame1, line0, line1 = map(int, burst.groups())
        if not 1 <= phase <= len(rows):
            return None
        row = rows[phase - 1]
        target_rows = row.get("target_bytes", 16384) // 1024
        if (index != len(row["bursts"]) or not 0 < count <= target_rows or
                max(frame0, frame1) > 0xffffffff or max(line0, line1) >= 800):
            return None
        guarded = row["reason"] == "row-budget" and index == row["copies"]
        if index < row["copies"] or guarded:
            valid_count = count < target_rows if guarded else count == target_rows
            if not (valid_count and row["begin_us"] <= edge <= start < end <= row["end_us"] and
                    start - edge <= 128 and end - edge <= 500 and frame0 == frame1 and
                    770 <= line0 <= 772 and line0 <= line1 < 792):
                return None
            if index and (edge <= row["bursts"][-1]["end_us"] or frame0 == row["bursts"][-1]["frame"]):
                return None
        row["bursts"].append(dict(bytes=count * 1024, edge_us=edge, begin_us=start, end_us=end,
                                  elapsed_us=end - edge, frame=frame0, lines=[line0, line1]))
    if any(not row["copies"] <= len(row["bursts"]) <= row["copies"] + (row["reason"] != "none")
           for row in rows):
        return None
    for row, line in zip(rows, overlaps):
        observed = re.fullmatch(r"hsw-copy-overlap: phase=(\d+) blit_us=(\d+)", line)
        if not observed or int(observed[1]) != row["phase"]:
            return None
        blit = int(observed[2])
        if blit and series:
            if (row["reason"] == "load-timeout" or not row["begin_us"] < blit <= row["end_us"] or
                    (row["bursts"] and blit >= row["bursts"][0]["edge_us"])):
                return None
        elif blit:
            if (not row["copies"] or row["reason"] == "load-timeout" or
                    not row["bursts"][0]["end_us"] < blit <= row["end_us"] or
                    (len(row["bursts"]) > 1 and blit >= row["bursts"][1]["edge_us"])):
                return None
        elif row["reason"] in ("none", "row-budget") or row["copies"] > (0 if series else 1):
            return None
        row["desktop_blit_us"] = blit
        row["desktop_blit_matched"] = bool(blit) and any(
            load["begin_us"] <= blit <= load["end_us"] for load in loads)
    if series:
        return copy_series_result(rows, limits, loads, exits, desktop, completion, max_passes)
    if not completion:
        return dict(status="INCOMPLETE", passes=rows, desktop_frames=len(loads))
    if (len(rows) != 2 or rows[0]["end_us"] >= rows[1]["begin_us"] or
            any(row["reason"] != "none" or not row["desktop_frames"] for row in rows) or
            (overlaps and not all(row["desktop_blit_matched"] for row in rows)) or
            desktop != ["hsw-vblank-desktop: state=exited active=2 status=0"] or
            len(loads) < 10 or len(exits) != 1 or int(exits[0][1]) < len(loads) or
            int(exits[0][2]) < sum(load["bytes"] for load in loads)):
        return dict(status="INCOMPLETE", passes=rows, desktop_frames=len(loads))
    return dict(status="QUALIFIED", passes=rows, desktop_frames=len(loads), copy_bytes=16384)


def copy_series_result(rows, limits, loads, exits, desktop, completion, max_passes):
    stop = None
    if limits:
        limit = re.fullmatch(r"hsw-copy-limit: phase=(\d+) burst=([0-2]) rows=(\d+) at=(\d+) frame=(\d+) line=(\d+)",
                             limits[0])
        if not limit or not rows:
            return None
        phase, index, count, at, frame, line = map(int, limit.groups())
        last = rows[-1]
        if (last["reason"] != "row-budget" or phase != last["phase"] or index != last["copies"] or
                len(last["bursts"]) != index + 1):
            return None
        partial = last["bursts"][index]
        if (count * 1024 != partial["bytes"] or frame != partial["frame"] or
                not partial["end_us"] <= at <= last["end_us"] or not partial["lines"][1] <= line < 800 or
                (line < 792 and at - partial["edge_us"] <= 400)):
            return None
        stop = dict(phase=phase, burst=index, bytes=last["target_bytes"], written_bytes=partial["bytes"],
                    at_us=at, frame=frame, line=line)
    clean = (completion and desktop == [f"hsw-vblank-desktop: state=exited active={len(rows)} status=0"] and
             len(loads) >= 10 and len(exits) == 1 and int(exits[0][1]) >= len(loads) and
             int(exits[0][2]) >= sum(load["bytes"] for load in loads) and
             all(a["end_us"] < b["begin_us"] for a, b in zip(rows, rows[1:])))
    covered = clean and all(row["desktop_blit_matched"] and row["desktop_frames"] for row in rows)
    status = "INCOMPLETE"
    if covered and all(row["reason"] == "none" for row in (rows[:-1] if stop else rows)):
        if stop:
            status = "BOUNDED"
        elif len(rows) == max_passes:
            status = "QUALIFIED"
    qualified = [rows[i]["target_bytes"] for i in range(0, len(rows) - 1, 2)
                 if clean and all(row["reason"] == "none" and row["desktop_blit_matched"] for row in rows[i:i + 2])]
    return dict(status=status, passes=rows, desktop_frames=len(loads),
                qualified_bytes=qualified, largest_qualified_bytes=max(qualified, default=0), guard_stop=stop)
