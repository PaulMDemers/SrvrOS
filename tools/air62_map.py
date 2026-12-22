"""Verify one Air6,2 off-screen mapping receipt and its nested preflight."""
import argparse
import json
from pathlib import Path
import re

from air62_scanout import fields, parse as survey

KEYS = ("ext count mismatch asls swsci nvs size fw pin route value maps retired compares "
        "wake samples release_ok acquire_polls release_polls park verified control fifo debug "
        "bound restored invalidate done")
STAGES = "skipped|layout|owner|firmware|pin|private|journal|maps|route|engine|restored"


FLIP_KEYS = ("plane_writes flips copies initial private final first latch last "
             "return_first return_latch return_last private_live surface")


def check_flip(m):
    if m["stage"] != "restored":
        if m["copies"] > 3 or any(m[k] for k in FLIP_KEYS.split() if k != "copies"):
            raise ValueError("Incomplete flip")
        return
    if (m["plane_writes"] != 2 or m["flips"] != 2 or m["copies"] != 3
            or m["private_live"] != 0x14000000 or m["surface"]
            or m["private"] != m["initial"]+1 or m["final"] != m["initial"]+2
            or m["final"] >= 0xffffffff or m["return_first"] < m["last"]):
        raise ValueError("Missing copy or primary surface confirmation")
    for prefix, hold in (("", 60), ("return_", 3)):
        first, latch, last = (m[prefix+k] for k in ("first", "latch", "last"))
        if not (first < 0xffffffff-100 and 1 <= latch-first <= 4
                and last-latch >= hold and last-first <= hold+6):
            raise ValueError("Invalid frame sequence")


MOTION_KEYS = "plane_writes flips copies draws slowest_us initial final return_last"


def check_motion(m, trace):
    if m["stage"] != "restored":
        if trace or m["copies"] > 3 or any(m[k] for k in MOTION_KEYS.split() if k != "copies"):
            raise ValueError("Incomplete motion")
        return
    if (m["plane_writes"] != 181 or m["flips"] != 181 or m["copies"] != 3 or m["draws"] != 180
            or m["final"] != m["initial"]+181 or m["final"] >= 0xffffffff
            or m["slowest_us"] > 8000000 or not re.fullmatch(rb"[0-9a-f]{3982}", trace)):
        raise ValueError("Incomplete motion sequence")
    frames = []
    for i in range(181):
        word = trace[i*22:(i+1)*22]
        first, count, delay, page = (int(word[a:b], 16) for a, b in ((0,8), (8,16), (16,17), (17,22)))
        expected = 0 if i == 180 else 0x14000 + (i%2)*2048
        if (page != expected or count != m["initial"]+i+1 or not 1 <= delay <= 4
                or first >= 0xffffffff-100 or (frames and first < frames[-1]["latch"])):
            raise ValueError(f"Unexpected motion transition {i}")
        frames.append(dict(first=first, latch=first+delay, count=count, live=page*4096))
    if not frames[-1]["latch"]+3 <= m["return_last"] <= frames[-1]["first"]+9:
        raise ValueError("Missing original surface dwell")
    m["frames"] = frames
    m["late_latches"] = sum(f["latch"]-f["first"] > 1 for f in frames)
    m["missed_refreshes"] = frames[-1]["latch"]-frames[0]["latch"]-180


PRESENT_KEYS = ("plane_writes flips copies draws slowest_us initial final started ended exited clean "
                "elapsed tiles partial damage checks late worst gap first last return_latch return_last surface")


SAVED_KEYS = ("wifi_total_tx wifi_total_rx wifi_leases wifi_auto_connected wifi_auto_attempts "
              "wifi_saves wifi_saved wifi_forgets wifi_profile_error wifi_gateway_tries "
              "wifi_gateway_ok wifi_manual_tries wifi_manual_ok")
WIFI_KEYS = ("wifi_attach wifi_start wifi_publish wifi_rows wifi_connected wifi_dhcp "
             "wifi_removed wifi_retired wifi_closed wifi_tx wifi_rx")
PROVIDER_KEYS = "boot battery ac fan cpu audio keyboard panel"
SERVICE_KEYS = "usb_wait usb_scan usb_upload usb_blocked usb_served usb_pairs usb_during_wait usb_rearmed usb_max"


def check_service(m):
    attempts = m["usb_wait"] + m["usb_scan"] + m["usb_upload"]
    if (m["usb_wait"] > 32*m["draws"] or m["usb_max"] > m["elapsed"]
            or m["usb_during_wait"] > min(m["usb_wait"], m["usb_served"])
            or m["usb_served"]-m["usb_during_wait"] > m["usb_scan"]+m["usb_upload"]
            or attempts > (2**64-1 if "max_progress_us" in m else 2**32) or m["usb_blocked"]+m["usb_served"] > attempts
            or max(m["usb_pairs"], m["usb_rearmed"]) > m["usb_served"]
            or (not m["started"] and any(m[k] for k in SERVICE_KEYS.split()))):
        raise ValueError("Invalid continuous service evidence")


PHASES = ("queue", "compose", "pack", "checks", "latch")
MODES = ("free", "drag")
LATENCY_KEYS = "unmatched " + " ".join(
    f"{mode}_{key}" for mode in MODES
    for key in ("count", *PHASES, "oldest", "peak", "over33"))


def pointer_timing(m):
    result = {}
    if m["unmatched"] + sum(m[k+"_count"] for k in MODES) > m["draws"]:
        raise ValueError("Excess pointer samples")
    for mode in MODES:
        n = m[mode+"_count"]
        sums = {key: m[mode+"_"+key] for key in PHASES}
        latest = sum(sums.values())
        oldest, peak, slow = (m[mode+"_"+k] for k in ("oldest", "peak", "over33"))
        if (not peak <= latest <= n*peak or not latest <= oldest <= n*m["elapsed"]
                or sums["pack"] > n*m["slowest_us"] or slow > n
                or bool(slow) != (peak > 33333) or latest < slow*33334
                or latest > slow*peak+(n-slow)*33333):
            raise ValueError("Invalid pointer timing")
        if n:
            result[mode] = dict(samples=n, mean_us={k: v/n for k, v in sums.items()},
                                newest_mean_us=latest/n, oldest_mean_us=oldest/n,
                                peak_us=peak, over_33333_us=slow)
    return result


def check_present(m):
    sustained = "max_progress_us" in m
    if sustained:
        gap = m["max_progress_us"]
        # One interval through each confirmed draw, then one through exit.
        if (gap > min(m["elapsed"], 55000000) or m["elapsed"] > (m["draws"]+1)*gap
                or m["slowest_us"] > gap or m["elapsed"] >= 2**64):
            raise ValueError("Invalid sustained desktop progress")
    if m["stage"] != "restored":
        if m["copies"] > 3 or any(m[k] for k in PRESENT_KEYS.split() if k != "copies"):
            raise ValueError("Unretired desktop")
        return
    n = m["draws"]
    flips = n+1 if n else 0
    if (m["clean"] != 1 or m["copies"] != 3 or m["surface"] or (not sustained and n > 4096)
            or m["started"] != m["ended"] or m["started"] > 1 or m["exited"] > 1
            or (not sustained and m["elapsed"] > 55000000) or m["slowest_us"] > m["elapsed"]
            or m["plane_writes"] != flips or m["flips"] != flips
            or m["initial"]+flips != m["final"] or m["final"] >= 0xffffffff):
        raise ValueError("Unsafe desktop handback")
    if not n:
        if any(m[k] for k in "tiles partial checks first last return_latch return_last late worst gap".split()):
            raise ValueError("Invalid empty desktop")
        return
    if (not m["started"] or not m["elapsed"] or m["checks"] != 2*n
            or not min(2,n)*1356 <= m["tiles"] <= n*1356
            or m["partial"] > max(n-2,0) or m["tiles"] > n*1356-m["partial"]
            or m["late"] > flips or not 1 <= m["worst"] <= 4
            or bool(m["late"]) != (m["worst"] > 1)
            or not m["first"]+n-1 <= m["last"] < m["return_latch"] < 0xffffffff
            or not 3 <= m["return_last"]-m["return_latch"] <= 8
            or not int(n>1) <= m["gap"] <= m["last"]-m["first"]):
        raise ValueError("Invalid desktop frame evidence")


def parse(data, release, require_v2=False, flip=False, motion=False, present=False, require_latency=False, require_service=False):
    if len(data) >= 12288 or not re.fullmatch("[0-9a-f]{16}", release):
        raise ValueError("Invalid mapping receipt size or release")
    header, _, body = data.partition(b"\n")
    pair = motion or present
    v2 = pair or flip or header.startswith(b"air62-map-v2 ")
    if require_v2 and not v2:
        raise ValueError("Missing firmware reservation evidence")
    schema = ("ext_end reservations " if v2 else "") + KEYS
    stages = STAGES + ("|reservation" if v2 else "")
    version = 2 if v2 else 1
    name = "air62-flip-v1" if flip else f"air62-map-v{version}"
    if motion:
        name = "air62-motion-v1"
    saved = present and header.startswith(b"air62-present-v8 ")
    wifi = saved or (present and header.startswith(b"air62-present-v7 "))
    providers = wifi or (present and header.startswith(b"air62-present-v6 "))
    sustained = providers or (present and header.startswith(b"air62-present-v5 "))
    repeated = sustained or (present and header.startswith(b"air62-present-v4 "))
    service = repeated or (present and header.startswith(b"air62-present-v3 "))
    if require_service and not service:
        raise ValueError("Missing continuous input evidence")
    latency = service or (present and header.startswith(b"air62-present-v2 "))
    if require_latency and not latency:
        raise ValueError("Missing pointer timing")
    if present:
        name = "air62-present-v3" if service else "air62-present-v2" if latency else "air62-present-v1"
    if repeated:
        name = "air62-present-v6" if providers else "air62-present-v5" if sustained else "air62-present-v4"
    if wifi:
        name = "air62-present-v8" if saved else "air62-present-v7"
    if flip or pair:
        stages += "|frame"
    suffix = fields(FLIP_KEYS) if flip else " plane_writes=0 flips=0"
    if motion:
        suffix = fields(MOTION_KEYS)
    if present:
        suffix = fields(PRESENT_KEYS + (" session epoch ram_home park_reuse" if repeated else "")
                        + (" max_progress_us" if sustained else "")
                        + (" " + PROVIDER_KEYS if providers else "")
                        + (" " + WIFI_KEYS if wifi else "")
                        + (" " + SAVED_KEYS if saved else "")
                        + (" " + SERVICE_KEYS if service else "")
                        + (" " + LATENCY_KEYS if latency else ""))
    match = re.fullmatch(rf"{name} release={release} stage=({stages})" + fields(schema)
                         + suffix, header.decode("ascii"))
    if not match:
        raise ValueError("Missing Air6,2 display receipt")
    m = {key: int(value, 16) for key, value in match.groupdict().items()}
    maps = 25 if pair else 23 if flip else 20
    bound = 2712 if pair else 1356
    span = 1484*4096 + (2*0x800000 if pair else 0)
    if motion:
        line, _, body = body.partition(b"\n")
        if not line.startswith(b"trace "):
            raise ValueError("Missing motion trace")
        trace = line[6:]
    if (m["samples"] > 2 or m["maps"] != m["retired"] or m["maps"] > maps
            or m["wake"] not in (0, 2) or m["release_ok"] != m["wake"]//2
            or m["compares"] > 2 or m["fw"] > 6
            or (m["wake"] and (m["compares"] != 2 or m["fw"] != 6 or m["maps"] != maps
                               or not 1 <= m["acquire_polls"] <= 4096 or not 1 <= m["release_polls"] <= 4096))):
        raise ValueError("Incomplete wake or cleanup")
    rows = []
    for _ in range(m["samples"]):
        line, _, body = body.partition(b"\n")
        if not re.fullmatch(rb"engine(?: w=00000000[0-9a-f]{8}){22}", line):
            raise ValueError("Invalid engine sample")
        rows.append([int(word[2:], 16) for word in line.split()[1:]])
    report = survey(body, release, require_ggtt=True)
    m.update(stage=match[1], engines=rows)
    reuse = repeated and m["session"] > 1
    if repeated and (not 1 <= m["session"] <= 9999 or m["ram_home"] > int(reuse)
                     or m["park_reuse"] > int(reuse) or (m["stage"] == "restored"
                     and (not m["epoch"] or m["park_reuse"] != int(reuse)))):
        raise ValueError("Invalid desktop session")
    if providers and (not 1 <= m["boot"] <= 9999 or m["ac"] > m["battery"] or
                      any(m[k] > 1 for k in PROVIDER_KEYS.split()[1:])):
        raise ValueError("Invalid provider status")
    if present:
        check_present(m)
        if service:
            check_service(m)
    elif motion:
        check_motion(m, trace)
    elif flip:
        check_flip(m)
    else:
        m.update(plane_writes=0, flips=0)
    report["mapping"] = m
    b, g = report["backing"], report["ggtt"]
    end = m["ext"] + m["count"]*4096
    if v2:
        if m["ext_end"] != end or m["reservations"] > 4:
            raise ValueError("Inconsistent external interval")
        if m["wake"] or m["stage"] == "restored":
            if (m["reservations"] != 4 or end <= 0x80000000 or end > b["table"]
                    or m["ext"] & 4095 or not 2 <= m["count"] <= 4096 or m["mismatch"]
                    or not m["pin"] or m["pin"] + span > m["ext"]
                    or ((m["asls"] & ~4095) < end and m["ext"] < m["asls"] + 8192)):
                raise ValueError("Unverified or overlapping firmware allocation")
    if m["stage"] != "restored":
        if any(m[k] for k in ("park", "verified", "bound", "restored", "invalidate", "done")):
            raise ValueError("Uncertain transition")
        report["review"].append("mapping " + m["stage"])
        return report
    if (report["review"] != ["occupied"] or b["result"] != "occupied" or not g["complete"]
            or m["wake"] != 2 or len(rows) != 2 or m["park"] != int(not reuse) or m["verified"] != 2
            or m["control"] != 0xf000 or m["debug"] or m["fifo"] == 0xffffffff or m["fifo"] & 127 <= 20
            or m["mismatch"] or m["route"] or m["value"] or m["done"] != 1 or m["invalidate"] != 2
            or m["bound"] != bound or m["restored"] != bound
            or m["pin"] % 0x800000 or not 0x10000000 <= m["pin"] <= 0x80000000-span
            or m["swsci"] != 0x8000 or m["asls"] & 3 or m["asls"] % 4096 > 4096-0x308
            or not m["nvs"] <= (m["asls"] & ~4095) or m["asls"] + 8192 > m["nvs"] + m["size"]
            or m["asls"] + 8192 > b["table"] or not 2 <= m["count"] <= 4096
            or m["ext"] & 4095 or (not v2 and m["ext"] < 0x80000000) or end > b["table"]):
        raise ValueError("Mapping transaction does not match the rehearsal")
    pos = rows[0][12]
    expected = [0]*12 + [pos, pos, 0x1ef0000, 0xf000 if reuse else 0xf001, 0, 0x200, pos, 0, 0, 0]
    if not 0 < pos < 65536 or pos & 7 or rows != [expected, expected]:
        raise ValueError("Inconsistent engine state")
    aperture = g["regions"]["aperture"]
    if (b["first"] != 0x8da00001 or b["table"] != 0x8d800000 or b["base"] != 0x8da00000
            or b["end"] != 0x8fa00000 or b["gc"] != 0x209 or b["arb"] != 0x16661056
            or b["tile"] or b["enabled"] != 1 or b["fence"] != 0x00fff02f00000001
            or aperture["external"] != m["count"] or aperture["stolen"] != 8192-1356
            or aperture["page0"] != 65536-8192+1-m["count"]
            or any(r["page0"] != r["end"]-r["start"] for r in g["regions"].values() if r["start"])):
        raise ValueError("Unexpected inherited GGTT layout")
    # The backing subreport correctly refused empty-slot admission.
    # The separate cooperative rehearsal accounts for the alias restore.
    report["review"] = []
    if saved and ((m["session"] > 1 and any(m[k] for k in SAVED_KEYS.split()))
                  or m["wifi_total_tx"] < m["wifi_tx"] or m["wifi_total_rx"] < m["wifi_rx"]
                  or m["wifi_auto_connected"] > m["wifi_auto_attempts"]
                  or m["wifi_gateway_ok"] > m["wifi_gateway_tries"] or m["wifi_gateway_tries"] > 6
                  or m["wifi_manual_ok"] > m["wifi_manual_tries"]):
        raise ValueError("Invalid Air6,2 session traffic evidence")
    if wifi:
        flags = [k for k in WIFI_KEYS.split() if k not in ("wifi_rows", "wifi_tx", "wifi_rx")]
        if (any(m[k] > 1 for k in flags) or m["wifi_rows"] > 24
                or (m["session"] > 1 and any(m[k] for k in WIFI_KEYS.split()))
                or m["wifi_start"] > m["wifi_attach"] or m["wifi_publish"] > m["wifi_start"]
                or m["wifi_removed"] > m["wifi_publish"] or m["wifi_connected"] > m["wifi_dhcp"]):
            raise ValueError("Invalid Air6,2 Wi-Fi evidence")
        if m["session"] == 1:
            required = WIFI_KEYS.split()
            if saved:
                required = required[:-2] + ["wifi_total_tx", "wifi_total_rx", "wifi_leases"]
                if m["wifi_profile_error"] or m["wifi_gateway_ok"] < 3 or m["wifi_manual_tries"] > m["wifi_manual_ok"]:
                    report["review"].append("check saved network and ping results")
            missing = [k for k in required if not m[k]]
            if missing:
                report["review"].append("unconfirmed " + ", ".join(missing))
    if providers:
        missing = [k for k in ("battery", "fan", "cpu", "audio", "keyboard", "panel") if not m[k]]
        if missing:
            report["review"].append("unavailable " + ", ".join(missing))
    if service and (not all(m[k] for k in ("usb_wait", "usb_scan", "usb_upload", "usb_during_wait"))
                    or m["usb_rearmed"] != m["usb_served"]):
        report["review"].append("incomplete continuous input service")
    if latency:
        report["pointer"] = pointer_timing(m)
        if len(report["pointer"]) != 2:
            report["review"].append("missing free motion or drag")
    if present and (not m["exited"] or m["draws"] < 3 or not m["damage"]):
        report["review"].append("incomplete desktop session")
    if present and m["late"]:
        report["review"].append("late desktop latches")
    if motion and (m["late_latches"] or m["missed_refreshes"]):
        report["review"].append("motion cadence")
    return report


def verify_sessions(reports):
    """Bind separately decoded display reports to one boot in launch order."""
    if len(reports) < 2:
        raise ValueError("Missing reopened Home")
    for index, report in enumerate(reports, 1):
        m = report["mapping"]
        if (report["release"] != reports[0]["release"] or m.get("session") != index
                or m["stage"] != "restored" or not m["exited"] or not m["draws"]):
            raise ValueError("Incomplete desktop session")
        if index > 1 and (m.get("boot") != prior.get("boot") or m["epoch"] <= prior["epoch"] or m["initial"] != prior["final"]
                          or m["engines"][0][12] != prior["engines"][0][12]
                          or any(m[k] != prior[k] for k in ("pin", "ext", "ext_end", "asls", "nvs", "size"))):
            raise ValueError("Discontinuous desktop handback")
        prior = m


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    parser.add_argument("release")
    kind = parser.add_mutually_exclusive_group()
    kind.add_argument("--require-v2", action="store_true")
    kind.add_argument("--present", action="store_true", help="verify a synchronized USB Home session")
    kind.add_argument("--motion", action="store_true", help="verify all 181 motion transitions")
    kind.add_argument("--flip", action="store_true", help="require an identical-frame trial receipt")
    parser.add_argument("--require-latency", action="store_true", help="require a v2 desktop receipt")
    parser.add_argument("--require-service", action="store_true", help="require a v3 input service receipt")
    args = parser.parse_args()
    with args.report.open("rb") as stream:
        print(json.dumps(parse(stream.read(12288), args.release, args.require_v2, args.flip, args.motion, args.present, args.require_latency, args.require_service), indent=2))
