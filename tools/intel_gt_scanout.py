"""Check a saved Air scanout receipt against its source-bound trial release."""
import argparse
from pathlib import Path
import re


def receipt(log, release, volume, version=1, peer_steps=False, *, progress_updates=None, desktop=False, trackpad=False, paced=False, air71=False):
    if air71 and (version != 3 or progress_updates != 64 or (desktop and not (paced and trackpad))):
        raise ValueError("Air7,1 requires v3 scanout or the paced trackpad desktop")
    pages = 1184 if air71 else 1484
    digest = 0x838140d40161c1a5 if air71 else 0xf71421456a483ba5
    def fields(tag, strings=()):
        rows = [line for line in log.splitlines() if line.startswith(tag + ": ")]
        if not rows or len(set(rows)) != 1:
            raise ValueError("Missing or conflicting " + tag)
        pairs = [part.split("=", 1) for part in rows[-1].split()[1:]]
        values = {k: v if k in strings else int(v, 0) for k, v in pairs}
        if len(values) != len(pairs):
            raise ValueError("Duplicate field in " + tag)
        return values

    options = [line.split("=", 1)[1].split() for line in log.splitlines()
               if line.startswith("laptop-capture: boot options=")]
    def unique_option(key, value):
        return [part for part in options[0] if part.startswith(key + "=")] == [key + "=" + value]

    if paced and not trackpad:
        raise ValueError("Paced desktop requires trackpad evidence")
    ring = ("gt-desktop-v3" if paced else "gt-desktop-v2" if trackpad else
            "gt-desktop-v1" if desktop else f"gt-bootstrap-scanout-v{version}")
    if (len(options) != 1 or not re.fullmatch("[0-9a-f]{16}", release)
            or version not in (1, 2, 3) or (peer_steps and version != 3)
            or (progress_updates is not None and (version != 3 or peer_steps or progress_updates not in (50, 59, 61, 64)))
            or not unique_option("srvros.desktop-release", release)
            or not unique_option("srvros.workspace-volume", volume)
            or not unique_option("srvros.intel-ring", ring)
            or (trackpad and (not desktop or not unique_option("srvros.trackpad", "gestures")))
            or log.splitlines().count("laptop-capture: completed=yes") != 1):
        raise ValueError("Wrong or incomplete boot session")
    crc = fields("intel-native-crc")
    scanout = fields("intel-native-scanout")
    result = fields("intel-native-return")
    if version >= 2:
        state = fields("intel-present", ("stop", "import", "transport"))
        if not (state["stop"] == "restored" and state["import"] == "ready"
                and state["transport"] in ("acpi", "uefi") and state["entry"] == 3
                and (state["ring"], state["disables"]) in ((1, 1), (2, 0))
                and result["epoch"] == 1 + state["disables"]
                and state["passes"] == state["reset"] == state["flip"] == 2
                and state["verified"] == 2 * (pages + 172) and state["measured"] == 1
                and state["slot"] == state["expected"] == state["actual"] == 0):
            raise ValueError("Incomplete live preflight or presentation")
    updates = progress_updates or (39 if peer_steps else 31)
    if version == 3 and fields("intel-progress") != {"step": 99 if updates >= 59 else 90, "updates": updates}:
        raise ValueError("Missing or incomplete progress record")
    if progress_updates is not None:
        readers = fields("intel-present-readers")
        expected = dict(primary=1, reads=112, retired=10, aux=14, stable=1, blockers=0, traffic=4)
        # The original 50-update stage predates the pinned video path.
        if updates >= 59 or "pinned" in readers:
            expected.update(pinned=4, traffic_reads=100, traffic_maps=26, traffic_retired=26)
        if readers != expected:
            raise ValueError("Incomplete display reader checks")
        if updates >= 59 and fields("intel-present-writer") != dict(
                pages=pages, banks=2, traffic=2, witness=1, paired=0):
            raise ValueError("Incomplete display writer checks")
        if updates >= 61:
            banks = fields("intel-present-banks")
            elapsed = banks.pop("us", 0)
            if banks != dict(pins=1, releases=1, rounds=2, banks=8) or not 0 < elapsed <= 10000:
                raise ValueError("Incomplete or late GPU bank checks")
    if not (0 < crc["original"] < 0xffffffff and 0 < crc["alternate"] < 0xffffffff
            and crc["original"] == crc["return"] != crc["alternate"]
            and scanout["stage"] == 9 and scanout["restored"] == 1
            and scanout["digest"] == digest and scanout["stores"] == 2 * pages
            and scanout["invalidations"] == 2 and scanout["forward"] == scanout["back"] == 3
            and scanout["frames"] >= 6 and 0 < scanout["us"] <= 1000000
            and result["epoch"] > 0 and result["surface"] == 0x10200000
            and result["writes"] == 2 and result["live"] == result["smi_fault"] == 0
            and result["peers"] == 20 and result["dma_restored"] == 1):
        raise ValueError("Incomplete flip, image comparison or handback")
    if desktop:
        d = fields("intel-desktop")
        image_tiles = pages - 128
        frames, sessions, tiles = d.get("frames", 0), d.get("sessions", 0), d.get("tiles", 0)
        if (progress_updates != 64 or sessions != 1 or frames < 3 or not 2 * image_tiles <= tiles <= image_tiles * frames
                or fields("intel-desktop-process") != {"process_exited": 1}
                or d != dict(v=1, step=9, sessions=1, frames=frames, retired=frames+1,
                             tiles=tiles, stores=4 * pages, invalidations=2, front=2, bound=0,
                             active=0, fault=0, released=1)):
            raise ValueError("Incomplete desktop rotation or handback")
        if trackpad:
            pad = fields("intel-desktop-input")
            movement = fields("desktop-motion")
            if not (pad.get("ready") == pad.get("after") == 1 and pad.get("slot", 0) > 0
                    and pad.get("errors") == pad.get("malformed") == 0
                    and 0 <= pad.get("motion_before", -1) < pad.get("motion_after", 0)
                    and 0 < movement.get("cursor_frames", 0) <= frames
                    and 0 < movement.get("drag_frames", 0) <= frames):
                raise ValueError("Missing trackpad motion or presented window drag")
        if paced:
            pace = fields("intel-desktop-pace")
            required = {"fast", "slow", "acks", "masks", "polling", "fallback", "imr", "ier",
                        "gaps", "gap_us", "one", "two", "wait_us"}
            if (set(pace) != required or min(pace.values()) < 0 or pace["polling"] or
                    pace["fast"] + pace["slow"] != frames + 1 or pace["slow"] < 2 or
                    not 0 < pace["wait_us"] <= frames * 100000 or
                    not pace["one"] + pace["two"] <= pace["gaps"] < frames or
                    not pace["gaps"] <= pace["gap_us"] <= pace["gaps"] * 100000):
                raise ValueError("Invalid desktop pacing counters")
            if pace["fallback"]:
                raise ValueError("Conservative desktop fallback used, fast rotation unverified")
            if (not pace["fast"] or pace["acks"] != frames + 1 or pace["masks"] != 2 or
                    pace["ier"] & 16 or not pace["imr"] & 16):
                raise ValueError("Missing primary flip completion or mask restoration")
    return crc


if __name__ == "__main__":
    import hardware_boot as boot
    parser = argparse.ArgumentParser()
    parser.add_argument("release")
    parser.add_argument("exit_log", type=Path)
    args = parser.parse_args()
    if not boot.RELEASE_RE.fullmatch(args.release):
        parser.error("Invalid release")
    manifest = boot.verify(boot.STAGE / args.release, args.release)
    version = manifest["config_version"]
    if not version.startswith((boot.AIR_SCANOUT, boot.AIR_PRESENT, boot.AIR_PROGRESS)):
        parser.error("Expected a scanout stage")
    volume = boot.LAPTOP_PROBE_RE.fullmatch(version)[1]
    from air71_service import EFI_HASH
    air71 = manifest["sha256"].get(boot.AIR_HANDOFF) == EFI_HASH
    print("Saved scanout receipt matches", args.release,
          receipt(args.exit_log.read_text(errors="replace"), args.release, volume, manifest["native_scanout_version"],
                  manifest.get("peer_steps_version") == 1, progress_updates=manifest.get("progress_updates"),
                  desktop=version.startswith(boot.AIR_DESKTOP), trackpad=version.startswith(boot.AIR_DESKTOP_INPUT),
                  paced=version.startswith(boot.AIR_DESKTOP_PACED), air71=air71))
