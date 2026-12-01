"""Strict receipts for the inherited Air7,2 eDP baseline trial."""
import re

from intel_display_backing import backing_result
from intel_display_capture import capture_result

PROFILE = "intel-edp-baseline-v1"
CYCLE_PROFILE = "intel-edp-cycle-v1"
FLR_PREFLIGHT_PROFILE = "intel-edp-flr-preflight-v1"
DARK_WELL_PROFILE = "intel-edp-dark-well-v1"
PCI_HOLD_PROFILE = "intel-edp-pci-hold-v1"
DARK_PWM_PROFILE = "intel-edp-dark-pwm-v1"
DARK_PPS_PROFILE = "intel-edp-dark-pps-v1"
SPAN_HANDOFF_PROFILE = "intel-edp-span-handoff-v1"
SPAN_DRAIN_PROFILE = "intel-edp-span-drain-v1"
PREFIX = "ram-usb-v1-intel-edp-baseline-"
SUMMARY = "intel-edp-baseline"
GRAPHICS_DRAIN_SCHEMA = ("v stop begin end open held restored pci_writes frame0 frame1 vtd_begin vtd_end "
                         "initial final polls reads guards attempts writes uncertain reason complete retired retained")
GRAPHICS_DRAIN_HEX = ("open", "held", "restored", "initial", "final")
SCHEMAS = {
    SUMMARY: "v complete same changed retained pte_writes reset",
    "intel-edp-window": "v sample status reason events writes restored retained hash port buf tp pll cdclk",
    "intel-edp-poll": "v sample iir",
    "intel-edp-crc": "v sample event frame value",
    "intel-edp-phy": "v sample entry low high",
    "intel-edp-pattern": "v repeat",
    "intel-edp-platform": "v samples writes reason acquired released retained begin end",
    "intel-edp-platform-word": ("v phase bios driver kvmr debug fuse pll cdclk gate chicken "
                               "pps_status pps_ctl pps_on pps_off pps_div cpu_pwm cpu_duty pch_pwm pch_duty"),
    "intel-edp-cycle-preflight": ("v complete hash blockers imr ier iir aux fitter audio "
                                 "ddi_b ddi_c ddi_d ddi_e wm1 wm2 wm3"),
    "intel-edp-cycle": ("v attempted complete stage shutdown_error restore_error restore_result offset word panel "
                        "aux dark_hash crc_checks crc0 crc1 mask_before mask_live mask_after mask_writes "
                        "mask_restored shutdown_writes restore_writes well_released retired retained"),
    "intel-edp-panel-off": "v outcome samples first last elapsed_us mask_error",
    "intel-edp-flr-preflight": "v complete pixels configs bytes released reset",
    "intel-edp-flr-pixels": "v phase digest elapsed_us",
    "intel-edp-flr-config": "v phase index word",
    "intel-edp-dark-well": "v complete samples writes elapsed_us",
    "intel-edp-dark-well-word": "v phase bios driver pps",
    "intel-edp-pci-hold": "v complete samples writes polls elapsed_us settle_us first_clear_us cpu_copy digest backing retained",
    "intel-edp-pci-hold-word": "v phase command af",
    "intel-edp-rc6": "v seq begin_us end_us core residency wake_ack",
    "intel-edp-candidate": "v phase slot complete reads retired begin_us end_us command af left target right",
    "intel-edp-dark-census": ("v first end_slot complete entries empty first_empty framebuffer_aliases "
                             "maps retired begin_us end_us command pte_writes"),
    "intel-edp-live-ggtt": ("v first end_slot complete entries empty first_empty zero_start zero_pages "
                            "framebuffer_aliases maps retired begin_us end_us command stop frame0 frame1 backing pte_writes"),
    "intel-edp-cpu-guard": "v stage reason aperture physical pages tables0 tables1 tables2",
    "intel-edp-span-handoff": ("v slot pages physical aperture original hash stop survey_stop entries maps retired_maps "
                              "matches aliases reread guard reason readers reader_flags command af0 af1 fuse0 fuse1 "
                              "frame0 frame1 smi0 smi1 begin end acquired pinned blocked returned retained "
                              "gpu_writes candidate_writes authority"),
    "intel-edp-span-requester": ("v phase begin end asls swsci unit dmar reserved_base reserved_end "
                                "version cap ecap root gsts reads"),
    "intel-edp-span-drain": GRAPHICS_DRAIN_SCHEMA,
    "intel-edp-reader-sample": "v n begin end fences blockers vga fbc fbc_status ddi psr psr_status trans",
    "intel-edp-reader-pipe": "v n pipe primary cursor sprite left live_left",
    "intel-edp-reopen": "v seq check at ok read got want",
    "intel-edp-pwm": "v complete retained writes elapsed_us before_ctl before_data after_ctl after_data",
    "intel-edp-pps": "v complete retained samples writes wait_us program_us initial_status idle_status",
    "intel-edp-pps-word": "v phase on off div",
}
FLR_ROWS = ("intel-edp-flr-preflight", "intel-edp-flr-pixels", "intel-edp-flr-config")
WELL_ROWS = ("intel-edp-dark-well", "intel-edp-dark-well-word")
HOLD_ROWS = ("intel-edp-pci-hold", "intel-edp-pci-hold-word")
PPS_ROWS = ("intel-edp-pps", "intel-edp-pps-word")
DARK_CENSUS_STOPS = ("complete", "owner", "geometry", "clock", "cache", "map", "alias", "read", "retire")
DARK_CENSUS_ALIAS = ("alias_phase alias_reason alias_level alias_checked alias_detail "
                     "alias_pages alias_leaves alias_pat alias_flags alias_sizes").split()
SCANOUT_SPANS = (12352, 13888)
SCANOUT_PAGES = 1536
LIVE_GGTT_V2 = "first_pte span0 span1 matches0 matches1 aliases0 aliases1".split()


def recipe(command, *, cycle=False, flr=False, dark_well=False, pci_hold=False, dark_pwm=False, dark_pps=False,
           handoff=False, drain=False):
    flr = flr or dark_well or pci_hold or dark_pwm or dark_pps
    cycle = cycle or flr
    subtest = ("dark-pps" if dark_pps else "dark-pwm" if dark_pwm else "pci-hold" if pci_hold else
               "dark-well" if dark_well else "preflight")
    match = re.fullmatch(
        r"srvros.storage=ram srvros.workspace-volume=([0-9a-f]{8}) "
        r"srvros.desktop-release=([0-9a-f]{16}) srvros.capture=intel-display "
        r"srvros.intel-backing=read-only srvros.intel-cache=read-only "
        r"srvros.intel-edp-baseline=on" +
        (r" srvros.intel-edp-cycle=on" if cycle else "") +
        (r" srvros.intel-edp-flr=" + subtest if flr else "") +
        (r" srvros.intel-edp-handoff=" + ("drain" if drain else "one") if handoff else "") +
        r" srvros.capture-failure=reboot", command)
    if not match:
        raise ValueError("Invalid eDP baseline recipe")
    return dict(volume=match[1], release=match[2])


def rows_of(text):
    rows = {name: [] for name in SCHEMAS}
    for line in text.splitlines():
        name, _, data = line.partition(": v=")
        if name not in rows or not data:
            continue
        row = {}
        for item in ("v=" + data).split():
            key, _, value = item.partition("=")
            if key in row or not re.fullmatch(r"0x[0-9a-fA-F]{1,16}|[0-9]{1,20}", value):
                raise ValueError("Malformed eDP field")
            row[key] = int(value, 16 if value.startswith("0x") else 10)
        versions = (1, 2, 3, 4, 5) if name == "intel-edp-pci-hold" else (1,)
        keys = SCHEMAS[name].split()
        if name == "intel-edp-dark-census":
            versions = (1, 2, 3)
            if row["v"] >= 2:
                keys.append("stop")
            if row["v"] == 3:
                keys.extend(DARK_CENSUS_ALIAS)
        if name == "intel-edp-live-ggtt":
            versions = (1, 2, 3, 4)
            if row["v"] >= 2:
                keys.extend(LIVE_GGTT_V2)
        if name == "intel-edp-span-handoff":
            versions = (1, 2, 3)
            if row["v"] >= 2:
                keys.extend(("ports", "requester_samples", "requester_failure"))
        if row.keys() != set(keys) or row["v"] not in versions or any(v >= 1 << 64 for v in row.values()):
            raise ValueError("Unsupported eDP row")
        rows[name].append(row)
    return rows


def platform_result(rows, *, native):
    summaries = rows["intel-edp-platform"]
    samples = rows["intel-edp-platform-word"]
    if not summaries and not samples:
        return False
    if len(summaries) != 1 or not rows["intel-edp-pattern"]:
        raise ValueError("Missing eDP platform summary or reference pattern")
    p = summaries[0]
    if (p["samples"] > 4 or p["writes"] > 2 or p["reason"] > 6 or
            [s["phase"] for s in samples] != list(range(p["samples"])) or
            p["end"] < p["begin"] or any(p[k] > 1 for k in ("acquired", "released", "retained"))):
        raise ValueError("Invalid eDP platform result")
    if any(s[k] >= 1 << 32 for s in samples for k in s if k not in ("v", "phase")):
        raise ValueError("Invalid eDP platform register")
    if not native and (p["writes"] or p["acquired"] or p["released"] or p["samples"]):
        raise ValueError("VM reached native eDP platform access")
    if p["retained"] != bool(p["writes"] and not p["released"]):
        raise ValueError("Unretired eDP driver request")
    if p["acquired"] and (p["samples"] < 2 or not p["writes"]):
        raise ValueError("Missing eDP driver acquisition evidence")
    if not p["released"]:
        return False
    if (p["samples"] != 4 or p["writes"] != 2 or not p["acquired"] or p["retained"] or
            not 0 < p["end"] - p["begin"] < 600000 or p["reason"] not in (0, 5)):
        raise ValueError("Invalid eDP driver release")
    first = samples[0]
    period, duty = first["pch_duty"] >> 16, first["pch_duty"] & 0xffff
    if ((first["bios"], first["driver"], first["kvmr"], first["debug"]) !=
            (0xc0000000, 0x40000000, 0x40000000, 0x40000000) or
            first["fuse"] & (1 << 24) or (first["pll"], first["cdclk"]) != (0x4c000000, 674) or
            first["pps_status"] & 0xb800000f != 0x80000008 or first["pps_ctl"] & 0xd != 5 or
            first["cpu_pwm"] & (1 << 31) or not first["pch_pwm"] & (1 << 31) or
            not 0 < period or duty > period):
        raise ValueError("Invalid inherited eDP platform profile")
    for phase, row in enumerate(samples):
        driver = 0xc0000000 if phase in (1, 2) else 0x40000000
        if row != {**first, "phase": phase, "driver": driver}:
            raise ValueError("eDP platform changed during the well request")
    return True


def cycle_preflight(rows, *, native):
    entries = rows["intel-edp-cycle-preflight"]
    if not entries:
        return None
    if len(entries) != 1 or not rows["intel-edp-platform"]:
        raise ValueError("Missing eDP cycle platform evidence")
    r = entries[0]
    if (r["complete"] > 1 or r["blockers"] > 255 or
            any(r[k] >= 1 << 32 for k in r if k != "hash")):
        raise ValueError("Invalid eDP cycle preflight result")
    if not native and any(r[k] for k in r if k != "v"):
        raise ValueError("VM reached native eDP cycle preflight")
    if r["complete"]:
        tests = [r["imr"] >> 31, r["ier"] >> 31, r["iir"] >> 31, r["aux"] >> 31,
                 r["fitter"] >> 31, r["audio"] & 0x444,
                 (r["ddi_b"] | r["ddi_c"] | r["ddi_d"] | r["ddi_e"]) >> 31,
                 (r["wm1"] | r["wm2"] | r["wm3"]) >> 31]
        if not r["hash"] or r["blockers"] != sum(bool(test) << bit for bit, test in enumerate(tests)):
            raise ValueError("eDP cycle blockers contradict the register values")
    return r


def cycle_result(rows, *, native, baseline_complete, preflight):
    entries = rows["intel-edp-cycle"]
    if len(entries) != 1 or preflight is None:
        raise ValueError("Missing native eDP cycle evidence")
    c = entries[0]
    flags = ("attempted", "complete", "mask_restored", "well_released", "retired", "retained")
    if (any(c[k] > 1 for k in flags) or any(c[k] >= 1 << 32 for k in c if k != "dark_hash") or
            c["stage"] > 8 or c["shutdown_error"] > 9 or c["restore_error"] > 9 or
            c["restore_result"] > 12 or c["panel"] > 6 or c["crc_checks"] > 2 or
            c["mask_writes"] > 2 or c["shutdown_writes"] > 9 or c["restore_writes"] > 128):
        raise ValueError("Invalid native eDP cycle values")
    if not native and any(c[k] for k in c if k != "v"):
        raise ValueError("VM reached native eDP cycle access")
    if (c["retired"] and c["retained"] or
            (not c["attempted"] and any(c[k] for k in c if k not in ("v", "retired", "retained"))) or
            (c["attempted"] and (not baseline_complete or not (c["well_released"] or c["retained"]))) or
            (c["mask_writes"] and c["mask_before"] != preflight["imr"]) or
            (c["mask_restored"] and c["mask_after"] != c["mask_before"])):
        raise ValueError("Contradictory native eDP cycle lifetime")
    finished = c["stage"] == 8 and c["retired"] and not c["retained"]
    if c["complete"] != finished:
        raise ValueError("Contradictory native eDP cycle completion")
    if finished:
        reference = rows["intel-edp-crc"][10]["value"]
        if (not c["attempted"] or not c["well_released"] or
                any(c[k] for k in ("shutdown_error", "restore_error", "restore_result")) or
                c["panel"] != 6 or c["crc_checks"] != 2 or
                (c["crc0"], c["crc1"]) != (reference, reference) or
                c["dark_hash"] != preflight["hash"] or preflight["blockers"] != 1 or
                preflight["ier"] or preflight["iir"] or
                c["mask_writes"] != 2 or not c["mask_restored"] or
                c["mask_live"] != c["mask_before"] & 0x7fffffff or
                c["shutdown_writes"] != 9 or not c["restore_writes"]):
            raise ValueError("Native eDP cycle lacks dark backing, CRC or mask restoration proof")
    return c


def panel_off_result(rows, cycle, *, native):
    entries = rows["intel-edp-panel-off"]
    if not entries:
        return None
    if len(entries) != 1:
        raise ValueError("Duplicate eDP panel-off evidence")
    off = entries[0]
    outcome = off["outcome"]
    if (outcome > 3 or off["samples"] > 3501 or off["mask_error"] > 9 or
            any(off[key] >= 1 << 32 for key in ("first", "last")) or
            (not native and any(off[k] for k in off if k != "v")) or
            (off["mask_error"] and (not cycle["attempted"] or cycle["mask_restored"])) or
            (not off["samples"] and (off["first"] or off["last"])) or
            (not outcome and any(off[key] for key in ("samples", "elapsed_us"))) or
            (outcome and (cycle["stage"] < 5 or cycle["shutdown_writes"] < 8)) or
            (cycle["stage"] > 5 and outcome != 3)):
        raise ValueError("Invalid eDP panel-off receipt")
    if outcome == 2 and (not off["samples"] or off["elapsed_us"] < 350000 or cycle["shutdown_error"] != 4):
        raise ValueError("Missing eDP panel-off deadline evidence")
    if outcome == 3 and (not off["samples"] or off["elapsed_us"] >= 350000 or off["last"] & 0xb0000000):
        raise ValueError("Missing completed eDP panel-off status")
    return off


def dark_well_result(rows, *, native, display):
    summaries, samples = (rows[k] for k in WELL_ROWS)
    if len(summaries) != 1:
        raise ValueError("Missing dark well summary")
    s = summaries[0]
    complete = len(samples) == 3 and s["writes"] == 2 and bool(s["elapsed_us"])
    if (s["samples"] > 3 or [w["phase"] for w in samples] != list(range(s["samples"])) or
            s["writes"] > 2 or not s["samples"] - 1 <= s["writes"] <= s["samples"] or
            s["elapsed_us"] >= 100000 or (not samples and s["elapsed_us"]) or
            s["complete"] != complete or (display["complete"] and not complete) or
            ((samples or s["writes"]) and (not native or display["stage"] < 6)) or
            (s["writes"] and not complete and not display["retained"])):
        raise ValueError("Invalid dark well coverage")
    for w in samples:
        if (w["bios"] != 0xc0000000 or w["driver"] != (0x40000000 if w["phase"] == 1 else 0xc0000000) or
                w["pps"] >= 1 << 32 or w["pps"] & 0xb0000000):
            raise ValueError("Display well or panel power changed unexpectedly")
    return s


def pci_reopen_result(rows, summary):
    checks = rows["intel-edp-reopen"]
    if summary["v"] == 1:
        if checks:
            raise ValueError("Unexpected legacy PCI reopen receipt")
        return None
    if bool(checks) != (summary["samples"] >= 4):
        raise ValueError("Missing or premature PCI reopen receipt")
    platform = (0x45400, 0x45408, 0x4540c, 0x130040, 0x46200, 0xc2020, 0xc2004,
                0xc7208, 0xc720c, 0xc7210, 0x45404, 0x48250, 0xc8250, 0xc8254)
    fences = [(9, 0x100000), (10, 0), (11, 0x100000)]
    plan = [(1, 0), *((2, offset) for offset in platform), (3, 0), (4, 0), (5, 0),
            (6, 0), (7, 0), (8, 0), *fences]
    if summary["v"] >= 3:
        plan[1 + len(platform):1 + len(platform)] = [(21, 0), (22, 4)]
    for first in (0, 512, 1024):
        page = 0x800000 + first * 8
        plan.extend(((12, page), (13, first), (14, page)))
    plan.extend((*fences, (6, 1), (7, 1), (8, 1), (15, 0), (16, 0), (17, 0), (18, 0), (19, 0), (20, 0)))
    if len(checks) > len(plan) or (summary["backing"] and len(checks) != len(plan)):
        raise ValueError("Invalid PCI reopen receipt coverage")
    for seq, (row, (check, at)) in enumerate(zip(checks, plan)):
        where = row["at"]
        allowed = (row["check"], where) == (check, at)
        if not row["ok"]:
            if check == 22:
                allowed = row["check"] == 22 and where <= 4
            elif check == 10:
                allowed = row["check"] == check and where < 32
            elif check == 13:
                allowed = row["check"] == check and at <= where < min(at + 512, 1484)
            elif check == 17:
                allowed = ((row["check"] in (17, 18) and where < 1350) or
                           (row["check"] == 19 and where < 1382400))
        elif check in (21, 22):
            driver = 0x40000000 if check == 21 else 0xc0000000
            allowed = allowed and row["read"] and row["got"] == row["want"] == driver
        elif check in (17, 18, 19):
            count = 1350 if check != 19 else 1382400
            allowed = allowed and row["read"] and row["got"] == row["want"] == count
        if (not allowed or row["seq"] != seq or row["ok"] > 1 or row["read"] > 1 or
                (not row["read"] and row["got"]) or
                (not row["ok"] and (seq != len(checks) - 1 or summary["backing"]))):
            raise ValueError("Invalid PCI reopen check")
    check_names = (
        "display lease", "platform register", "framebuffer setup", "display source ownership",
        "translation admission", "live endpoint read", "endpoint PCI Command", "endpoint match",
        "fence mapping", "fence contents", "fence unmap", "GGTT mapping", "PTE contents",
        "GGTT unmap", "translation close", "backing digest", "framebuffer page guard",
        "framebuffer page mapping", "framebuffer contents", "framebuffer close",
        "release driver well", "recover display resources",
    )
    if checks and not checks[-1]["ok"]:
        return dict(checks[-1], name=check_names[checks[-1]["check"] - 1])
    if len(checks) not in (0, len(plan)):
        raise ValueError("Truncated PCI reopen receipt")
    return None


def dark_rc6_result(points, hold):
    if hold["v"] < 4:
        if points:
            raise ValueError("Unexpected legacy RC6 samples")
        return None
    if (len(points) > 2 or (points and hold["samples"] < 2) or
            (hold["writes"] >= 2 and len(points) != 2)):
        raise ValueError("Invalid dark RC6 sample coverage")
    for i, p in enumerate(points):
        if (p["seq"] != i or not hold["settle_us"] <= p["begin_us"] <= p["end_us"] <= hold["elapsed_us"]
                or p["end_us"] >= 2000000 or (i and p["begin_us"] < points[0]["end_us"] + 2000)
                or any(p[k] >= 1 << 32 for k in ("core", "residency", "wake_ack"))):
            raise ValueError("Invalid dark RC6 sample")
    observation = dict(samples=points)
    if len(points) == 2:
        observation["counter_delta_ticks_mod32"] = (points[1]["residency"] - points[0]["residency"]) & 0xffffffff
    return observation


def candidate_result(points, config, hold, display, *, native):
    if hold["v"] < 5:
        if points:
            raise ValueError("Unexpected legacy eDP candidate evidence")
        return None
    if (len(points) > 3 or (points and not native) or
            (len(points) >= 2 and (hold["samples"] < 4 or display["stage"] < 6)) or
            (len(points) == 3 and not hold["complete"]) or
            (display["complete"] and len(points) != 3)):
        raise ValueError("Invalid eDP candidate coverage")
    words = ("left", "target", "right")
    original = next((r["word"] for r in config if r["phase"] == 0 and r["index"] == 3), None)
    for i, point in enumerate(points):
        reads, command = point["reads"], point["command"]
        begin, end = point["begin_us"], point["end_us"]
        expected = (original & 0xffff0000) | (0x402 if i == 1 else 7) if original is not None else None
        valid_complete = (reads == 3 and point["retired"] == 1 and 0 < begin < end < begin + 100000)
        if (point["phase"] != i or point["slot"] != 12292 or reads > 3 or point["retired"] > 1 or
                point["complete"] > 1 or (point["complete"] and not valid_complete) or point["af"] or
                (reads and not command) or (end and (not begin or end < begin)) or
                (command and (not begin or command != expected)) or
                (i and begin and points[i-1]["end_us"] and begin < points[i-1]["end_us"]) or
                any(point[k] for k in words[reads:]) or any(point[k] == 2**64-1 for k in words[:reads])):
            raise ValueError("Invalid eDP candidate sample")
    preserved = len(points) == 3 and all(p["complete"] for p in points) and all(
        p[k] == points[0][k] for p in points[1:] for k in words)
    return dict(samples=points, preserved=preserved)


def dark_census_result(rows, points, hold, pixels, *, native):
    if not rows:
        return None
    if not native or len(rows) != 1 or hold["samples"] < 4 or len(points) < 2:
        raise ValueError("Missing dark GGTT census ownership boundary")
    census = rows[0]
    first, end_slot = census["first"], census["end_slot"]
    entries, empty, first_empty = (census[key] for key in ("entries", "empty", "first_empty"))
    maps, retired = census["maps"], census["retired"]
    begin, end = census["begin_us"], census["end_us"]
    dark = points[1]
    limit = end_slot - first
    if ((first, end_slot) != (8704, 65536) or census["pte_writes"] or census["complete"] > 1 or
            not 0 < dark["begin_us"] <= begin <= end or
            (dark["end_us"] and begin < dark["end_us"]) or
            (len(points) == 3 and points[2]["begin_us"] and end > points[2]["begin_us"]) or
            not 0 <= retired <= maps <= limit // 512 or maps - retired > 1 or
            not 0 <= entries <= maps * 512 or not 0 <= empty + census["framebuffer_aliases"] <= entries or
            (empty == 0 and first_empty) or (empty and not first <= first_empty < first + entries) or
            (census["command"] and (census["command"] & 0xffff) != 0x402) or
            (census["command"] and dark["command"] and census["command"] != dark["command"]) or
            (maps and not census["command"]) or (hold["complete"] and maps != retired)):
        raise ValueError("Invalid dark GGTT census scope")
    if census["complete"] and (entries != limit or maps != limit // 512 or retired != maps or
                               not 0 < end - begin < 500000):
        raise ValueError("Incomplete dark GGTT census marked complete")
    report = dict(survey=census, write_authority=False)
    if census["v"] >= 2:
        stop = census["stop"]
        if (stop >= len(DARK_CENSUS_STOPS) or bool(census["complete"]) != (stop == 0) or
                (stop == 8) != (maps != retired) or (not census["command"] and stop != 1) or
                len(pixels) < 2 or [p["phase"] for p in pixels[:2]] != [0, 1] or
                not pixels[0]["digest"] or pixels[0]["digest"] != pixels[1]["digest"]):
            raise ValueError("Invalid dark GGTT census stop or framebuffer verification")
        report["stop"] = DARK_CENSUS_STOPS[stop]
    if census["v"] == 3:
        witness = {name.removeprefix("alias_"): census[name] for name in DARK_CENSUS_ALIAS}
        phase, reason, level, checked, detail, pages, leaves, pat, flags, sizes = witness.values()
        verified = False
        if not maps:
            valid = not any(witness.values())
        elif phase == 4:
            valid = not (reason or level or detail) and checked == pages == leaves == 1 and pat < 8 and flags < 8 and sizes in (1, 2, 4)
            verified = valid and (pat, flags, sizes) == (2, 4, 1)
        else:
            valid = phase < 4 and 1 <= reason <= 19 and level <= 4 and checked <= 1 and not (pages or leaves or pat or flags or sizes)
        if (not valid or (stop == 6 and (not maps or verified)) or
                (maps and not verified and (stop not in (6, 8) or entries > (maps - 1) * 512))):
            raise ValueError("Invalid dark GGTT census alias witness")
        report["alias"] = dict(witness, verified=verified)
    return report


def live_ggtt_result(rows, baseline, reference, *, native, cycle, backing=None, guard_rows=(), retained=False):
    if not rows:
        if guard_rows:
            raise ValueError("CPU guard without a live GGTT census")
        return None
    if cycle or len(rows) != 1:
        raise ValueError("Unexpected live GGTT survey")
    s = rows[0]
    first, end_slot, count = (s[k] for k in ("first", "end_slot", "entries"))
    begin, end, stop = (s[k] for k in ("begin_us", "end_us", "stop"))
    maps, retired = s["maps"], s["retired"]
    frames = tuple(s[k] for k in ("frame0", "frame1"))
    first_expected = 0 if s["v"] >= 2 else 65536
    stops = (*DARK_CENSUS_STOPS, "cpu-guard", "display-readers")[:len(DARK_CENSUS_STOPS) + max(0, s["v"] - 2)]
    geometry = ("v", "first", "end_slot", "span0", "span1")
    if ((first, end_slot) != (first_expected, 1048576) or s["pte_writes"] or
            (not begin and any(v for k, v in s.items() if k not in geometry)) or
            (begin and (not native or end < begin or bool(s["complete"]) != (stop == 0))) or
            s["complete"] > 1 or stop >= len(stops) or
            not 0 <= maps - retired <= 1 or (stop == 8) != (maps != retired) or
            not 0 <= count <= 512 * maps <= end_slot - first or
            s["empty"] + s["framebuffer_aliases"] > count or s["zero_pages"] > s["empty"] or
            bool(s["empty"]) != bool(s["zero_pages"]) or
            (s["empty"] and not first <= s["first_empty"] <= s["zero_start"] < s["zero_start"] + s["zero_pages"] <= first + count) or
            (not s["empty"] and (s["first_empty"] or s["zero_start"])) or
            max(*frames, s["command"]) >= 1 << 32 or (maps and s["command"] & 0xffff != 7)):
        raise ValueError("Invalid live GGTT survey")
    delta = (frames[1] - frames[0]) & 0xffffffff
    if s["complete"] and (not baseline or count != end_slot - first or not 0 < end - begin < 2000000 or
                          not 0 < delta <= 240 or s["backing"] != reference or not reference):
        raise ValueError("Incomplete live GGTT coverage or display verification")
    report = dict(survey=s, stop=stops[stop] if begin else "before-survey",
                  frame_delta=delta if s["complete"] else None, write_authority=False)
    if s["v"] >= 2:
        if (s["span0"], s["span1"]) != SCANOUT_SPANS or (count and not s["first_pte"]):
            raise ValueError("Invalid scanout span geometry")
        if s["first_pte"]:
            b = backing["summary"] if backing else None
            if (not b or not backing["observation_complete"] or b["ggtt_bytes"] != 0x800000 or
                    s["first_pte"] != b["stolen_base"] + 4097 or
                    any(word["first"] != s["first_pte"] for word in backing["rows"]["sample"]) or
                    (s["first_pte"] & ~4095) + (s["span1"] + SCANOUT_PAGES) * 4096 > b["stolen_end"]):
                raise ValueError("Live scanout spans detached from backing observation")
        spans = []
        for i, slot in enumerate(SCANOUT_SPANS):
            seen = max(0, min(SCANOUT_PAGES, count - slot))
            if s[f"matches{i}"] > seen or s[f"aliases{i}"] > count - seen:
                raise ValueError("Impossible live scanout span counts")
            spans.append(dict(slot=slot, pages=SCANOUT_PAGES, matches=s[f"matches{i}"],
                              outside_aliases=s[f"aliases{i}"]))
        if (sum(span["matches"] + span["outside_aliases"] for span in spans) +
                s["empty"] + s["framebuffer_aliases"] > count):
            raise ValueError("Overlapping live census categories")
        report["scanout_spans"] = spans
        report["layout_matches"] = bool(s["complete"] and all(
            span["matches"] == span["pages"] and not span["outside_aliases"] for span in spans))
    if s["v"] >= 3:
        if len(guard_rows) != 1:
            raise ValueError("Missing native CPU aperture guard receipt")
        g = guard_rows[0]
        stage, reason = g["stage"], g["reason"]
        tables = [g[f"tables{i}"] for i in range(3)]
        expected = (0xb0000000 + SCANOUT_SPANS[0] * 4096,
                    (s["first_pte"] & ~4095) + SCANOUT_SPANS[0] * 4096, SCANOUT_PAGES * 2)
        if not s["first_pte"]:
            expected = (0, 0, 0)
        if ((g["aperture"], g["physical"], g["pages"]) != expected or
                stage > 3 or reason > 15 or any(not 0 < n <= 256 for n in tables[:stage]) or any(tables[stage:]) or
                (not s["first_pte"] and (stage or reason)) or (s["first_pte"] and not stage and stop != 9) or
                (count and not stage) or (stage in (1, 2) and not retained) or
                (s["first_pte"] and bool(reason) != (stage < 3)) or
                (s["complete"] and stage != 3)):
            raise ValueError("Invalid CPU aperture guard coverage or retirement")
        report["cpu_guard"] = g
        report["cpu_exclusion_verified"] = report["layout_matches"] and stage == 3
    elif guard_rows:
        raise ValueError("Unexpected CPU guard for legacy live GGTT census")
    return report


def live_readers_result(live, samples, pipes, *, capture, backing):
    if not live or live["survey"]["v"] < 4:
        if samples or pipes:
            raise ValueError("Unexpected live display readers")
        return None
    survey, guard = live["survey"], live["cpu_guard"]
    count = len(samples)
    if (count > 2 or (survey["complete"] and count != 2) or (survey["entries"] and not count) or
            (count and not guard["stage"]) or [s["n"] for s in samples] != list(range(count)) or
            [(p["n"], p["pipe"]) for p in pipes] != [(n, p) for n in range(count) for p in range(3)]):
        raise ValueError("Invalid live display reader coverage")
    if not count:
        return dict(samples=[], pipes=[], stable=False, layout_clear=False)
    if not capture or not capture["observation_complete"] or not backing or not backing["observation_complete"]:
        raise ValueError("Missing original eDP reader identity")
    primary = next(p["control"] for p in capture["rows"]["pipe"] if (p["sample"], p["pipe"]) == (1, 0))
    route = next((r["ddi"], r["config"]) for r in capture["rows"]["transcoder"]
                 if (r["sample"], r["transcoder"]) == (1, 3))
    aux_keys = ("vga", "fbc", "fbc_status", "ddi", "psr", "psr_status", "trans")
    pipe_keys = ("primary", "cursor", "sprite", "left", "live_left")
    other_fence = any(f["index"] and f["raw"] & 1 for f in backing["rows"]["fence"])
    previous = survey["begin_us"]
    observations = []
    for n, sample in enumerate(samples):
        aux = tuple(sample[k] for k in aux_keys)
        triple = tuple(tuple(p[k] for k in pipe_keys) for p in pipes[n * 3 : (n + 1) * 3])
        if (not 0 < previous < sample["begin"] < sample["end"] <= survey["end_us"] or
                sample["fences"] != 32 or any(word >= 0xffffffff for row in (*triple, aux) for word in row)):
            raise ValueError("Invalid live display reader words or timing")
        vga, fbc, fbc_status, ddi, psr, psr_status, trans = aux
        blockers = (
            int(triple != ((primary, 0, 0, 0, 0), (0,) * 5, (0,) * 5))
            | (int(not vga & (1 << 31)) << 1)
            | (int(bool(fbc & (1 << 31) or fbc_status & 0xfff)) << 2)
            | (int(bool(psr & (1 << 31) or psr_status & (7 << 29))) << 3)
            | (int((ddi, trans) != route or route != (0x82200000, 0xc0000000)) << 4)
            | (int(other_fence) << 5)
        )
        if blockers != sample["blockers"]:
            raise ValueError("Invalid live display reader blocker classification")
        previous = sample["end"]
        observations.append((triple, aux))
    stable = count == 2 and observations[0] == observations[1]
    return dict(samples=samples, pipes=pipes, stable=stable,
                layout_clear=bool(live["cpu_exclusion_verified"] and stable and not any(s["blockers"] for s in samples)))


def pci_hold_result(rows, *, native, display):
    summaries, samples = (rows[k] for k in HOLD_ROWS)
    if len(summaries) != 1:
        raise ValueError("Missing PCI decode hold summary")
    s = summaries[0]
    n = s["samples"]
    if (n > 5 or [w["phase"] for w in samples] != list(range(n)) or
            s["writes"] > 4 or not n - 1 <= s["writes"] <= n or s["polls"] > 99 or
            not s["polls"] * 100 <= s["settle_us"] < 10000 or s["elapsed_us"] < s["settle_us"] or
            s["first_clear_us"] > s["settle_us"] or
            any(s[key] > 1 for key in ("cpu_copy", "backing", "complete", "retained")) or
            (not native and any(v for k, v in s.items() if k != "v")) or
            (n and display["stage"] < 6) or (s["retained"] and not display["retained"]) or
            s["retained"] != bool(s["writes"] and not s["complete"])):
        raise ValueError("Invalid PCI decode hold coverage")
    expected = (7, 0x403, 0x400, 0x402, 7)
    if n:
        first = [r["word"] for r in rows["intel-edp-flr-config"] if r["phase"] == 0 and r["index"] == 3]
        if first != [samples[0]["command"]] or first[0] >= 1 << 32 or first[0] & 0x10ffff != 0x100007:
            raise ValueError("PCI decode hold is detached from the original configuration")
        for w, command in zip(samples, expected):
            if (w["command"] != (first[0] & 0xffff0000) | command or w["af"] not in (0, 0x100) or
                    (w["phase"] and w["af"])):
                raise ValueError("Invalid PCI command or AF status")
    pixels = rows["intel-edp-flr-pixels"]
    if ((n >= 2 and (s["polls"] < 2 or not 100 <= s["first_clear_us"] <= s["settle_us"] - 100)) or
            (s["digest"] and n < 3) or
            (s["cpu_copy"] and (n < 3 or not pixels or s["digest"] != pixels[0]["digest"])) or
            (n >= 4 and not s["cpu_copy"]) or (s["backing"] and (n < 4 or len(pixels) < 2)) or
            (n == 5 and (not s["backing"] or s["elapsed_us"] >= 2000000)) or
            s["complete"] != (n == 5) or (display["complete"] and not s["complete"])):
        raise ValueError("Contradictory PCI decode hold completion")
    return s


def flr_result(rows, *, native, display, handoff_complete=True):
    summaries, pixels, config = (rows[key] for key in FLR_ROWS)
    if len(summaries) != 1:
        raise ValueError("Missing eDP FLR preflight summary")
    s = summaries[0]
    if (s["pixels"] > 3 or s["configs"] > 3 or s["bytes"] not in (0, 6144 * 900) or
            s["released"] > 1 or s["complete"] > 1 or s["reset"] or
            (not native and any(s[k] for k in s if k != "v")) or
            ((pixels or s["released"]) and not s["bytes"]) or
            [p["phase"] for p in pixels] != list(range(s["pixels"])) or
            [(r["phase"], r["index"]) for r in config] !=
            [(i, j) for i in range(s["configs"]) for j in range(16)]):
        raise ValueError("Invalid eDP FLR preflight coverage")
    if any(not p["digest"] or not 0 < p["elapsed_us"] < 2000000 or
           p["digest"] != pixels[0]["digest"] for p in pixels):
        raise ValueError("eDP FLR pixel copy differs")
    for n in range(s["configs"]):
        w = [r["word"] for r in config[16*n:16*(n+1)]]
        if (any(value >= 0xffffffff for value in w) or
                w[:3] != [0x16268086, 0x03000009, 0x011b106b] or
                w[3] & 0x100007 != 0x100007 or
                w[9] & 255 != 0x90 or w[10] & 65535 != 0xd005 or
                w[11] & 0x7ffff != 0x2a401 or w[12] & 3 or
                w[13] != 0x03060013 or w[14] & ~0x100 or
                (n and w != [r["word"] for r in config[:16]])):
            raise ValueError("eDP FLR config differs")
    complete = (display["complete"] and s["pixels"] == s["configs"] == 3 and
                bool(s["released"]) and handoff_complete)
    if complete != s["complete"] or (s["released"] and not display["retired"]):
        raise ValueError("Contradictory eDP FLR preflight completion")
    return s


def pwm_result(rows, *, native, display):
    if len(rows["intel-edp-pwm"]) != 1:
        raise ValueError("Missing eDP PWM result")
    pwm = rows["intel-edp-pwm"][0]
    registers = ("before_ctl", "before_data", "after_ctl", "after_data")
    done = bool(pwm["complete"])
    if (pwm["complete"] > 1 or pwm["retained"] != bool(pwm["writes"] and not done) or
            pwm["writes"] > 5 or any(pwm[key] >= 1 << 32 for key in registers) or
            (not native and any(value for key, value in pwm.items() if key != "v")) or
            (pwm["writes"] and display["stage"] < 6) or
            (display["complete"] and not done) or (pwm["retained"] and not display["retained"])):
        raise ValueError("Invalid eDP PWM result")
    if done:
        before = (pwm["before_ctl"], pwm["before_data"])
        platform = rows["intel-edp-platform-word"]
        if (pwm["writes"] != 5 or not 0 < pwm["elapsed_us"] < 25000 or
                before[0] != 0xc0000000 or before[1] >> 16 != 0x0ad9 or
                before[1] & 0xffff > before[1] >> 16 or not platform or
                before != (platform[0]["pch_pwm"], platform[0]["pch_duty"]) or
                before != (pwm["after_ctl"], pwm["after_data"])):
            raise ValueError("PWM did not restore the original state")
    return pwm


def pps_result(rows, *, native, display, panel_off):
    summaries, samples = (rows[key] for key in PPS_ROWS)
    if len(summaries) != 1:
        raise ValueError("Missing eDP panel timing summary")
    s = summaries[0]
    writes = s["writes"]
    if (s["samples"] > 3 or [w["phase"] for w in samples] != list(range(s["samples"])) or
            writes > 5 or (writes and not samples) or (len(samples) >= 2 and writes < 2) or
            (len(samples) == 3 and writes != 5) or
            any(s[k] > 1 for k in ("complete", "retained")) or
            s["retained"] != bool(writes and not s["complete"]) or
            (s["retained"] and not display["retained"]) or
            (display["complete"] and not s["complete"]) or
            (any(s[key] for key in ("samples", "writes", "wait_us", "program_us", "initial_status", "idle_status"))
             and (not native or display["stage"] < 6)) or
            any(w[k] >= 1 << 32 for w in samples for k in ("on", "off", "div")) or
            any(s[k] >= 1 << 32 for k in ("initial_status", "idle_status"))):
        raise ValueError("Invalid eDP panel timing coverage")
    if s["complete"]:
        platform = rows["intel-edp-platform-word"]
        if not platform:
            raise ValueError("Missing inherited panel timings")
        original = tuple(platform[0][k] for k in ("pps_on", "pps_off", "pps_div"))
        observed = [tuple(w[k] for k in ("on", "off", "div")) for w in samples]
        if (original != (0x007d0834, 0x02e409c4, 0x0004af06) or
                observed != [original, (0, 0, original[2]), original] or writes != 5 or
                s["wait_us"] >= 525000 or not 0 < s["program_us"] < 25000 or
                s["initial_status"] & 0xf0000000 or s["idle_status"] & 0xf8000000 or
                not panel_off or panel_off["outcome"] != 3 or
                (s["initial_status"] & 0x08000000 and
                 (s["wait_us"] < 1000 or not panel_off["last"] & 0x08000000))):
            raise ValueError("Panel timings did not restore after T12")
    return s


def graphics_drain_result(d, *, earliest, retained, close_io=False):
    if (d["stop"] > 6 or
            d["pci_writes"] > 2 or not 0 <= d["writes"] <= d["attempts"] <= 1 or d["polls"] > 256 or
            any(d[key] > 1 for key in ("complete", "retired", "retained", "uncertain")) or
            any(d[key] >= 1 << 32 for key in ("open", "held", "restored", "frame0", "frame1")) or
            d["retained"] > retained or d["retained"] and d["retired"] or
            d["pci_writes"] == 1 and not d["retained"] or
            d["pci_writes"] < 2 and d["restored"] or d["pci_writes"] < 1 and d["held"] or
            d["attempts"] and not d["pci_writes"] or
            (d["writes"] or d["uncertain"]) and not (d["complete"] or d["retained"]) or
            d["complete"] and (d["reason"] or d["uncertain"] or d["writes"] != 1)):
        raise ValueError("Invalid eDP span drain coverage")
    drained = bool(d["complete"])
    if drained and (not earliest <= d["begin"] <= d["vtd_begin"] < d["vtd_end"] <= d["end"] or
                    d["initial"] not in (0x0200000000000000, 0x1203000000000000) or
                    d["final"] != 0x1203000000000000 or not d["polls"] or
                    d["reads"] != 43 + 7 * d["polls"] or d["guards"] != 45 + 8 * d["polls"]):
        raise ValueError("Invalid graphics remapper completion")
    held = not d["stop"]
    disabled = 5 if close_io else 4
    if held and (not drained or not d["retired"] or d["retained"] or d["pci_writes"] != 2 or
                 d["open"] & 0xffff != 7 or d["held"] != (d["open"] & ~disabled) or d["restored"] != d["open"] or
                 not 0 < (d["frame1"] - d["frame0"]) & 0xffffffff <= 6 or
                 not 0 < d["end"] - d["begin"] < 100000):
        raise ValueError("Incomplete PCI hold or display progress")
    return dict(raw=d, pci_hold_completed=held, remapper_drained=drained)


def span_drain_result(d, s, requesters):
    if s["stop"] not in (0, 12, 15, 16):
        if any(value for key, value in d.items() if key != "v"):
            raise ValueError("Unexpected eDP span drain activity")
        return dict(raw=d, pci_hold_completed=False, remapper_drained=False)
    if len(requesters) != 2 or bool(d["stop"]) != (s["stop"] == 15):
        raise ValueError("Invalid eDP span drain coverage")
    drain = graphics_drain_result(d, earliest=requesters[1]["end"], retained=s["retained"])
    if drain["pci_hold_completed"] and (d["open"] != s["command"] or (not s["stop"] and d["end"] >= s["end"])):
        raise ValueError("Invalid original PCI command or span drain timing")
    return drain


def span_handoff_result(text, rows, *, native, drain=False):
    reports = rows.pop("intel-edp-span-handoff")
    requesters = rows.pop("intel-edp-span-requester")
    drain_rows = rows.pop("intel-edp-span-drain")
    if len(reports) != 1 or len(drain_rows) != int(drain) or any(rows.values()):
        raise ValueError("Missing or mixed single-span handoff receipt")
    s, = reports
    steps = ("complete", "identity", "display-lease", "readonly-mmio", "geometry-and-backing", "reservation",
             "cpu-guard", "opening-sample", "full-ggtt-survey", "candidate-layout", "candidate-reread",
             "closing-sample", "retirement", "opening-requesters", "closing-requesters",
             "pci-remapper-drain", "post-drain-backing")
    booleans = ("acquired", "pinned", "blocked", "returned", "retained")
    complete = s["stop"] == 0
    if ((s["slot"], s["pages"]) != (SCANOUT_SPANS[0], SCANOUT_PAGES) or s["stop"] >= len(steps) or
            s["gpu_writes"] or s["candidate_writes"] or s["authority"] or any(s[k] > 1 for k in booleans) or
            s["returned"] > s["blocked"] or s["blocked"] > s["pinned"] or s["pinned"] > s["acquired"] or
            (s["guard"] in (1, 2) and not s["retained"]) or s["guard"] > 3 or s["reason"] > 15 or
            (s["v"] == 3) != drain or (s["v"] < 3 and s["stop"] > 14) or
            (s["v"] == 1 and (s["stop"] > 12 or requesters)) or
            s["survey_stop"] > 10 or not 0 <= s["maps"] - s["retired_maps"] <= 1 or
            (s["maps"] != s["retired_maps"] and not s["retained"]) or
            not 0 <= s["entries"] <= 512 * s["maps"] <= 1048576 or
            s["matches"] > min(SCANOUT_PAGES, max(0, s["entries"] - s["slot"])) or
            s["matches"] + s["aliases"] > s["entries"] or s["reread"] > SCANOUT_PAGES or
            s["readers"] > 2 or s["reader_flags"] > 63 or s["end"] < s["begin"] or
            (s["guard"] and not (s["blocked"] and s["original"])) or
            any(s[k] >= 1 << 32 for k in ("command", "af0", "af1", "fuse0", "fuse1", "frame0", "frame1", "smi0", "smi1")) or
            (not native and (s["stop"] != 1 or any(v for k, v in s.items() if k not in ("v", "slot", "pages", "stop"))))):
        raise ValueError("Invalid single-span handoff coverage")
    if s["original"]:
        backing = backing_result(text)
        b = backing["summary"] if backing and backing["observation_complete"] else None
        offset = s["slot"] * 4096
        if (not b or b["ggtt_bytes"] != 0x800000 or s["original"] != b["stolen_base"] + 4097 or
                s["physical"] != (s["original"] & ~4095) + offset or s["aperture"] != 0xb0000000 + offset or
                s["physical"] + s["pages"] * 4096 > b["stolen_end"]):
            raise ValueError("Single-span receipt detached from boot backing")
    elif s["physical"] or s["aperture"]:
        raise ValueError("Single-span receipt has no original PTE")
    frames = (s["frame1"] - s["frame0"]) & 0xffffffff
    if complete and (not native or not s["pinned"] or not s["returned"] or s["retained"] or s["guard"] != 3 or
                     s["reason"] or s["survey_stop"] or s["entries"] != 1048576 or not s["hash"] or
                     s["matches"] != SCANOUT_PAGES or s["aliases"] or s["reread"] != SCANOUT_PAGES or
                     s["readers"] != 2 or s["reader_flags"] or s["command"] & 65535 != 7 or
                     s["smi0"] != s["smi1"] or s["af0"] != s["af1"] or s["fuse0"] != s["fuse1"] or
                     s["af0"] == 0xffffffff or s["fuse0"] == 0xffffffff or not 0 < frames <= 240 or
                     not 0 < s["end"] - s["begin"] < 2000000):
        raise ValueError("Incomplete single-span handoff lifetime")
    if ("laptop-capture: completed=yes" in text.splitlines()) != complete:
        raise ValueError("Single-span handoff terminal mismatch")
    endpoint_report = {}
    if s["v"] >= 2:
        count = len(requesters)
        failures = (None, "owner", "dmar-resource", "cache-type", "pci-read", "map", "read-or-retire",
                    "unstable-endpoint", "closing-owner", "state-changed")
        failure = s["requester_failure"]
        if (s["ports"] != (8 if s["guard"] else 0) or s["requester_samples"] != count or
                count > 2 or (count and not s["ports"]) or (s["entries"] and not count) or
                (count == 2 and s["stop"] not in (0, 12, 14, 15, 16)) or (complete and count != 2) or
                failure >= len(failures) or bool(failure) != (s["stop"] in (13, 14)) or
                (s["stop"] == 13 and count) or (s["stop"] == 14 and count != (2 if failure == 9 else 1))):
            raise ValueError("Invalid held requester coverage")
        previous = s["begin"]
        for i, row in enumerate(requesters):
            if (row["phase"] != i or not 0 < previous < row["begin"] < row["end"] <= s["end"] or
                    (row["unit"], row["dmar"], row["reserved_base"], row["reserved_end"], row["reads"]) !=
                    (0xfed90000, 0x722775ad66626863, 0x8b800000, 0x90000000, 12) or
                    any(row[k] >= 0xffffffff for k in ("asls", "swsci", "version", "gsts")) or
                    not row["version"] or not row["cap"] or not row["ecap"]):
                raise ValueError("Invalid held requester endpoint")
            previous = row["end"]
        hardware_keys = ("asls", "swsci", "version", "cap", "ecap", "root", "gsts")
        stable = count == 2 and all(requesters[0][k] == requesters[1][k] for k in hardware_keys)
        if ((complete or s["stop"] in (15, 16)) and not stable) or (failure == 9 and stable):
            raise ValueError("Requester state changed during a complete handoff")
        endpoint_report = dict(requesters=requesters, requester_state_stable=stable, requester_failure=failures[failure],
            software_submission_excluded=complete, translation_enabled=[bool(r["gsts"] & (1 << 31)) for r in requesters],
            candidate_in_igd_rmrr=(requesters[0]["reserved_base"] <= s["physical"] and
                                   s["physical"] + s["pages"] * 4096 <= requesters[0]["reserved_end"]) if count else None)
        if drain:
            endpoint_report["drain"] = span_drain_result(drain_rows[0],s,requesters)
    return dict(version=1, complete=complete, diagnostic_complete=complete, native_complete=False,
                retained=bool(s["retained"]), span_handoff=dict(raw=s, stop=steps[s["stop"]],
                    frame_delta=frames if complete else None, software_loan_complete=complete,
                    gpu_accesses_drained=False, firmware_excluded=False, display_proxy_excluded=False,
                    write_authority=False, **endpoint_report))


def result(text, *, native=True, cycle=False, flr=False, dark_well=False, pci_hold=False, dark_pwm=False,
           dark_pps=False, handoff=False, drain=False):
    flr = flr or dark_well or pci_hold or dark_pwm or dark_pps
    cycle = cycle or flr
    rows = rows_of(text)
    if handoff:
        return span_handoff_result(text, rows, native=native, drain=drain)
    if rows.pop("intel-edp-span-handoff") or rows.pop("intel-edp-span-requester") or rows.pop("intel-edp-span-drain"):
        raise ValueError("Unexpected single-span handoff for baseline")
    summaries = rows[SUMMARY]
    windows = rows["intel-edp-window"]
    poll = rows["intel-edp-poll"]
    crc = rows["intel-edp-crc"]
    phy = rows["intel-edp-phy"]
    pattern = rows["intel-edp-pattern"]
    samples = list(range(3 if pattern else 2))
    if len(summaries) != 1 or [r["sample"] for r in windows] != samples or len(pattern) > 1:
        raise ValueError("Missing eDP summary/windows")
    if ((pattern or poll) and [r["sample"] for r in poll] != samples) or any(r["iir"] >= 1 << 32 for r in poll):
        raise ValueError("Invalid eDP IRQ polling rows")
    if [(r["sample"], r["event"]) for r in crc] != [(s, n) for s in samples for n in range(4)]:
        raise ValueError("Missing eDP CRC rows")
    if [(r["sample"], r["entry"]) for r in phy] != [(s, n) for s in samples for n in range(9)]:
        raise ValueError("Missing eDP PHY rows")
    summary = summaries[0]
    platform = rows["intel-edp-platform"]
    well_cycle = platform_result(rows, native=native)
    preflight = cycle_preflight(rows, native=native)
    if (summary["pte_writes"] or summary["reset"] or
            any(summary[key] > 1 for key in ("complete", "same", "changed", "retained")) or
            any(r["status"] > 2 or r["reason"] > (11 if preflight else 10 if platform else 9) or r["events"] > 4 or r["writes"] > 10 or
                r["restored"] > 1 or r["retained"] > 1 for r in windows) or
            any(r[key] >= 1 << 32 for r in crc for key in ("frame", "value"))):
        raise ValueError("Impossible eDP outcome")
    for sample, window in enumerate(windows):
        if window["status"] != 1:
            continue
        c = crc[sample * 4:sample * 4 + 4]
        if (window["reason"] or window["events"] != 4 or window["restored"] != 1 or window["retained"] or
                window["writes"] < 8 or not window["hash"] or window["port"] != 0x20000000 or
                not 0 < c[2]["value"] < 0xffffffff or c[2]["value"] != c[3]["value"] or
                not all(1 <= ((b["frame"]-a["frame"]) & 0xffffffff) <= 2 for a, b in zip(c, c[1:]))):
            raise ValueError("Invalid completed eDP window")
        if poll and poll[sample]["iir"] & 0xb0000000 != 0x10000000:
            raise ValueError("Completed eDP capture lacks clean CRC-done")
        for row in phy[sample * 9:sample * 9 + 9]:
            if (not row["low"] & 0xffffff or row["low"] & ~0x80ffffff or
                    not row["high"] & 31 or row["high"] & ~0x001f001f):
                raise ValueError("Invalid captured eDP PHY value")

    route = ("hash", "port", "buf", "tp", "pll", "cdclk")
    phy_words = [(r["low"], r["high"]) for r in phy]
    same = all(r["status"] == 1 and all(r[k] == windows[0][k] for k in route) and
               phy_words[s*9:s*9+9] == phy_words[:9] for s, r in enumerate(windows))
    if pattern:
        same = same and all(0 < ((crc[s*4]["frame"] - crc[s*4-1]["frame"]) & 0xffffffff) < 1 << 31
                            for s in (1, 2))
    changed = same and crc[2]["value"] != crc[6]["value"]
    repeat = bool(pattern and same and crc[2]["value"] == crc[10]["value"])
    if pattern and pattern[0]["repeat"] != repeat:
        raise ValueError("eDP repeat verdict contradicts the CRC")
    complete = changed and (not pattern or repeat)
    if preflight is not None:
        complete = complete and bool(preflight["complete"]) and preflight["hash"] == windows[-1]["hash"]
    retained = any(r["retained"] for r in windows)
    if platform and ((complete and (not well_cycle or platform[0]["reason"])) or
                     (platform[0]["retained"] and not windows[-1]["retained"])):
        raise ValueError("eDP platform result contradicts the CRC")
    if (summary["same"], summary["changed"], summary["complete"], summary["retained"]) != (same, changed, complete, retained):
        raise ValueError("eDP summary contradicts the raw rows")
    if cycle:
        observed = cycle_result(rows, native=native, baseline_complete=complete, preflight=preflight)
        panel_off = panel_off_result(rows, observed, native=native)
        retained = retained or bool(observed["retained"])
        complete = bool(observed["complete"])
    elif rows["intel-edp-cycle"] or rows["intel-edp-panel-off"]:
        raise ValueError("Unexpected display-cycle evidence for baseline")
    if dark_well:
        well = dark_well_result(rows, native=native, display=observed)
    else:
        for key in WELL_ROWS:
            if rows.pop(key):
                raise ValueError("Unexpected dark well evidence")
    if pci_hold:
        hold = pci_hold_result(rows, native=native, display=observed)
        reopen_failure = pci_reopen_result(rows, hold)
        dark_rc6 = dark_rc6_result(rows["intel-edp-rc6"], hold)
        candidate = candidate_result(rows["intel-edp-candidate"], rows["intel-edp-flr-config"], hold,
                                     observed, native=native)
        census = dark_census_result(rows["intel-edp-dark-census"], rows["intel-edp-candidate"], hold,
                                    rows["intel-edp-flr-pixels"], native=native)
        if census is None:
            del rows["intel-edp-dark-census"]
        if dark_rc6 is None:
            del rows["intel-edp-rc6"]
        if candidate is None:
            del rows["intel-edp-candidate"]
    else:
        for key in (*HOLD_ROWS, "intel-edp-reopen", "intel-edp-rc6", "intel-edp-candidate", "intel-edp-dark-census"):
            if rows.pop(key):
                raise ValueError("Unexpected PCI decode hold evidence")
    if dark_pwm:
        pwm = pwm_result(rows, native=native, display=observed)
    elif rows.pop("intel-edp-pwm"):
        raise ValueError("Unexpected eDP PWM evidence")
    if dark_pps:
        pps = pps_result(rows, native=native, display=observed, panel_off=panel_off)
    else:
        for key in PPS_ROWS:
            if rows.pop(key):
                raise ValueError("Unexpected eDP panel timing evidence")
    if flr:
        handoff = (not dark_well or bool(well["complete"])) and (not pci_hold or bool(hold["complete"]))
        handoff = handoff and (not pci_hold or candidate is None or candidate["preserved"])
        handoff = handoff and (not dark_pwm or bool(pwm["complete"])) and (not dark_pps or bool(pps["complete"]))
        flr_preflight = flr_result(rows, native=native, display=observed,
                                   handoff_complete=handoff)
        complete = bool(flr_preflight["complete"])
    else:
        for key in FLR_ROWS:
            if rows.pop(key):
                raise ValueError("Unexpected eDP FLR preflight evidence")
    if ("laptop-capture: completed=yes" in text.splitlines()) != complete:
        raise ValueError("Incomplete eDP terminal record")
    if not native and any(r["writes"] or r["restored"] for r in windows):
        raise ValueError("VM eDP access reached CRC writes")
    live_rows = rows.pop("intel-edp-live-ggtt")
    guard_rows = rows.pop("intel-edp-cpu-guard")
    reader_samples = rows.pop("intel-edp-reader-sample")
    reader_pipes = rows.pop("intel-edp-reader-pipe")
    new_census = any(row["v"] >= 2 for row in live_rows)
    backing = backing_result(text) if complete or (new_census and native) else None
    if complete:
        if not native or not backing or not backing["observation_complete"]:
            raise ValueError("Missing native framebuffer observation")
        b = backing["summary"]
        if (b["count"], b["offset"], b["tiled"], b["fence_matches"]) != (1356, 0, 1, 1):
            raise ValueError("Unexpected eDP framebuffer geometry")
    if not cycle:
        del rows["intel-edp-cycle"]  # Keep the original parser receipt shape.
    live_ggtt = live_ggtt_result(live_rows, complete, windows[-1]["hash"],
                                native=native, cycle=cycle, backing=backing, guard_rows=guard_rows, retained=retained)
    readers = live_readers_result(live_ggtt, reader_samples, reader_pipes,
                                  capture=capture_result(text) if reader_samples else None, backing=backing)
    if readers is not None:
        live_ggtt["readers"] = readers
    diagnostic_complete = complete and (not new_census or live_ggtt["survey"]["complete"] == 1)
    report = dict(version=1, complete=complete, native_complete=False, pattern_repeated=repeat,
                  well_cycle=well_cycle, cycle_preflight=preflight, diagnostic_complete=diagnostic_complete,
                  retained=retained, rows=rows)
    if live_ggtt is not None:
        report["live_ggtt"] = live_ggtt
    if cycle:
        report["display_cycle"] = observed
    if cycle and panel_off is not None:
        report["panel_off"] = panel_off
    else:
        del rows["intel-edp-panel-off"]
    if flr:
        report["flr_preflight"] = flr_preflight
    if dark_well:
        report["dark_well"] = well
    if dark_pwm:
        report["pwm"] = pwm
    if dark_pps:
        report["pps"] = pps
    if pci_hold:
        report["pci_hold"] = hold
        if dark_rc6 is not None:
            report["dark_rc6"] = dark_rc6
        if candidate is not None:
            report["candidate"] = candidate
        if census is not None:
            report["dark_census"] = census
        if hold["v"] >= 2:
            report["pci_reopen_failure"] = reopen_failure
        else:
            del rows["intel-edp-reopen"]
    return report


def checkpoint(pre, text, native=False, *, cycle=False, flr=False, dark_well=False, pci_hold=False, dark_pwm=False,
               dark_pps=False, handoff=False, drain=False):
    boot = "laptop-capture: boot options="
    a = [line[len(boot):] for line in pre.splitlines() if line.startswith(boot)]
    b = [line[len(boot):] for line in text.splitlines() if line.startswith(boot)]
    if len(a) != 1 or a != b or any(rows_of(pre).values()):
        raise ValueError("Invalid eDP baseline preflight checkpoint")
    mode = dict(cycle=cycle, flr=flr, dark_well=dark_well, pci_hold=pci_hold, dark_pwm=dark_pwm,
                dark_pps=dark_pps, handoff=handoff, drain=drain)
    recipe(a[0], **mode)
    prefixes = ("intel-display-", "intel-backing-", "intel-cache-")
    original = [line for line in pre.splitlines() if line.startswith(prefixes)]
    terminal = [line for line in text.splitlines() if line.startswith(prefixes)]
    if not original or original != terminal:
        raise ValueError("Changed eDP baseline preflight evidence")
    result(text, native=native, **mode)
    return True
