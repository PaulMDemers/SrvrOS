#!/usr/bin/env python3
"""Read one archived Air6,1 Home session. Never read settings, images or Wi-Fi keys."""
import argparse
import json
from pathlib import Path
import re


def require(ok, message):
    if not ok:
        raise ValueError(message)


def observations(folder, end):
    """Use only earlier snapshots whose successful flush the exit log confirms."""
    yield end
    for name in ("session-a.log", "session-b.log"):
        path = folder / name
        if not path.is_file() or path.is_symlink():
            continue
        data = path.read_text(errors="replace")
        stamps = re.findall(rf"^workspace-log: snapshot={re.escape(name)} monotonic_us=(\d+) ", data, re.M)
        if stamps and f"workspace-log: durable snapshot={name} monotonic_us={stamps[-1]}" in end.splitlines():
            yield data


def review(folder, combined=False):
    end = (folder / "exit.log").read_text(errors="replace")
    require("laptop-capture: completed=yes" in end.splitlines() and "air61-fixture:" not in end,
            "Missing completed native session")
    require("srvros.air61-wifi=profiles" in (folder / "boot.log").read_text(), "Wrong Home profile")
    # A rolled startup log should not hide independent exit measurements.
    issues = []

    def check(ok, message):
        if not ok:
            issues.append(message)

    snapshots = list(observations(folder, end))
    check(any("air-bcm4360: board=air61 mode=profiles" in text and
              "air-bcm4360-checkpoint: phase=detached clean=1 retired=1" in text and
              "air61-wifi: attached=1 armed=1" in text for text in snapshots), "Missing Wi-Fi startup")
    check("air-bcm4360-result: match=1 phase=home-complete retired=1 ready=1" in end and
          "exit_connected=1 epoch=1 stopped=1 cleared=1 retired=1" in end and
          "air-bcm4360: profiles=1 saves=0 forgets=0 scans=0 auto=1 losses=0 error=0" in end,
          "Review automatic join and retirement")

    def one(tag, first=""):
        lines = [x for x in end.splitlines() if x.startswith(tag + ": " + first)]
        require(len(lines) == 1, "Missing or duplicate " + tag)
        return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", lines[0])}

    keys = one("air61-keys", "down=")
    light = one("air61-keyboard")
    panel = one("air61-panel")
    power = one("desktop-battery-source")
    idle = one("desktop-battery-dim")
    flips = one("hsw-session")
    check(keys["baseline"] == keys["match"] == keys["stopped"] == light["off"] == 1 and
          keys["errors"] == keys["final"] == 0, "Review keyboard handback")
    check(panel["dims"] == panel["restores"] == idle["dims"] >= 1 and
          idle["shortest_us"] >= 60000000 and idle["input_restores"] >= 1 and
          panel["restored"] == 1 and panel["errors"] == 0, "Review panel dim and restoration")
    check(power["changes"] >= 2 and power["first_ac"] == power["last_ac"] == 1,
          "Review power transitions")
    result = dict(latches=flips["latches"], late=flips["late"], keyboard_peak=keys["peak"],
                  slider=light["slider"], panel_down=keys["lower"], panel_up=keys["raise"],
                  dims=panel["dims"], input_restores=idle["input_restores"],
                  shortest_us=idle["shortest_us"], ac_changes=power["changes"])
    if combined:
        save = one("air61-home-save")
        runtime = one("air61-runtime")
        check(save["committed"] == save["finished"] == 1 and save["dirty"] == save["discarded"] == 0,
              "Settings save incomplete")
        check(save["gateway_started"] == save["gateway_passed"] == 1, "Gateway run incomplete")
        check(keys["lower"] and keys["raise"], "Review F1/F2")
        check(runtime["samples"] > 0 and runtime["active"] == 0 and runtime["last_mw"] > 0 and
              0 < runtime["last_minutes"] <= 1440, "Review discharge estimates")
        check(any("deskd: screenshot saved status=0 path=/work/srvros-work/Screenshots/" in x
                  for x in snapshots), "Missing screenshot save")
        result.update(runtime)
    return result, issues


def appearance(folder):
    """Check the guided preset and a clean save, including on short reboots."""
    end = (folder / "exit.log").read_text(errors="replace")
    require("laptop-capture: completed=yes" in end.splitlines() and "air61-fixture:" not in end,
            "Missing completed native session")
    lines = [line for line in end.splitlines() if line.startswith("air61-appearance:")]
    require(len(lines) == 1, "Missing or duplicate appearance record")
    require("air61-home-save: committed=1 finished=1 discarded=0 dirty=0 " in end,
            "Settings save incomplete")
    require(lines[0].endswith(" accent=1 wallpaper=1"), "Expected Graphite and Sand at exit")
    return lines[0]


def verify_reload(first, second):
    require(first.resolve() != second.resolve() and first.name != second.name, "Need two sessions")
    def identity(folder):
        boot = (folder / "boot.log").read_text(errors="replace")
        ids = set(re.findall(r"\bsrvros\.workspace-volume=([0-9a-f]{8})\b", boot))
        releases = set(re.findall(r"\bsrvros\.desktop-release=([0-9a-f]{16})\b", boot))
        require(len(ids) == len(releases) == 1, "Ambiguous session identity")
        return ids, releases

    require(identity(first) == identity(second), "Release or workspace changed")
    appearance(first)
    require(appearance(second).startswith("air61-appearance: loaded=1 initial_accent=1 initial_wallpaper=1 "),
            "Graphite and Sand were not loaded before edits")


def report(folder, combined=False):
    result, issues = review(folder, combined)
    require(not issues, "\n".join(issues))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("--combined", action="store_true")
    parser.add_argument("--reopen", type=Path, help="second session from the same release and workspace")
    args = parser.parse_args()
    try:
        result, issues = review(args.session, args.combined)
        if issues:
            print(json.dumps(dict(issues=issues, measurements=result), indent=2))
            raise SystemExit(1)
        if args.reopen:
            verify_reload(args.session, args.reopen)
            result["appearance_reloaded"] = True
        print(json.dumps(result, indent=2))
    except (ValueError, OSError, KeyError) as exc:
        parser.error(str(exc))
