"""Cross-check saved Pro fence runs and Ubuntu returns. No hardware access."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import runpy

import pro112_fence
import pro112_reset_audit
import pro112_route_hold
from pro112_binding import require


def timing(row):
    # The sampler and fence use the boot CPU's timer_monotonic_us().
    # Use the final register read endpoint, before page retirement.
    passes = row["sample"]["passes"]
    times = row["fence"]["checked_us"]
    pro112_fence.check_times(times)
    require(len(passes) == 2, "two remapper passes required")
    prior = 0
    for p in passes:
        bounds = [p.get(key) for key in ("begin", "slot_begin", "slot_end", "end")]
        require(all(type(t) is int for t in bounds) and
                0 < bounds[0] <= bounds[1] < bounds[2] <= bounds[3] <= times[0] and prior <= bounds[0] and
                p["target_reads"] == 12 and p["retirement_verified"] and p["claim_released"],
                "remapper sample outside pre-fence interval")
        prior = bounds[3]
    end = passes[-1]["slot_end"]
    return times[0] - end, times[3] - end


def ubuntu(run, before, after, baseline, service):
    require(before["boot_id"] == run["prior_boot_id"] and before["boot_id"] != after["boot_id"] and
            all(re.fullmatch(r"[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}", b["boot_id"])
                for b in (before, after)), "wrong Ubuntu boot pair")
    state = before["state"]
    require(state == after["state"] and after["recovered"] is True and after["differences"] == {} and
            before["status"] == after["status"] == "0x810" and
            state["board"] == "Mac-3CBD00234E554E41" and state["bridge"] == "0000:00:1c.2" and
            state["identity"] == "0x43a014e4" and state["subsystem"] == "0x134106b" and
            state["revision_class"] == "0x2800003" and
            state["bars"] == ["0xa0600004", "0x0", "0xa0400004", "0x0"] and
            state["cores"] == [["0x812", "0x2A"], ["0x81A", "0x11"], ["0x83E", "0x02"]] and
            state["command"] == "0x6" and state["power"] == "D0" and state["driver"] == "bcma-pci-bridge" and
            state["width"] == "1" and state["speed"] == "2.5 GT/s PCIe" and
            state["iommu"] == "fed91000" and state["group_type"] == "DMA-FQ" and
            state["members"] == ["0000:02:00.0"], "Ubuntu PCI binding or group changed")
    # Preserve missing or failed service receipts even if the PCI pair matched.
    if service is None:
        return "missing"
    if service.get("passed") is False:
        return "failed"
    require(service.get("passed") is True and baseline and
            baseline["boot"] == before["boot_id"] and service["boot"] == after["boot_id"] and
            service["release"] == run["release"] and service["grub_unchanged"] is True and
            service["ubuntu_default_verified"] is True and service["firmware_order"] == "BootOrder: 0000,0080" and
            service["boot_next"] is None and service["next_entry"] is None and service["exfat"] == "clean" and
            baseline["first"] == baseline["second"] == service["first"] == service["second"] ==
            {"0x4": "0x8100006", "0x80": "0x18001000", "0x70": "0x18101000", "0x74": "0x0",
             "0x78": "0x0", "0x84": "0x0", "0xb4": "0x123c1f"}, "inconsistent return service evidence")
    return "matched"


class PayloadAudit:
    """Recheck local archives without following paths from the trial records."""

    required = frozenset({"exit.log", "pro112-fence:", "pro112-fence-end:"})

    def __init__(self, archive):
        import hardware_boot
        self.boot = hardware_boot
        self.observed = runpy.run_path(str(Path(__file__).with_name("trial")))["observed_receipts"]
        self.archive = archive
        self.verified = {}
        self.candidates = set()
        self.recovery = None
        self.starts, self.returns = set(), set()
        self.missing = []

    def payload(self, release, digest, volume):
        require(self.boot.RELEASE_RE.fullmatch(release), "invalid archive release")
        if release not in self.verified:
            path = self.archive / release
            manifest = self.boot.verify_files(path, release)
            self.verified[release] = (manifest, self.boot.digest(path / "manifest.json"))
        manifest, actual = self.verified[release]
        require(actual == digest and manifest["git_dirty"] is False and
                manifest["config_version"] == "ram-usb-v1-retina-desktop-" + volume,
                "wrong archived manifest, source state or workspace")
        return manifest

    def record(self, run, returned, data, live, replay):
        release, recovery = run["release"], run["recovery_release"]
        require(run["phase"] == "verified_installed_unarmed" and run["ubuntu_default_verified"] is True and
                run["firmware_order"] == "BootOrder: 0000,0080" and run["next_entry"] is None and
                run["boot_next"] is None and recovery != release and self.recovery in (None, recovery),
                "inconsistent recovery or boot selection")
        manifest = self.payload(release, run["qualification_manifest_sha256"], run["workspace_uuid"])
        require(manifest["git_head"] == run["source"] == run["qualification_source"], "unmatched source")
        self.payload(recovery, run["recovery_manifest_sha256"], run["workspace_uuid"])
        # A return boot can be the next trial's starting boot, but cannot
        # serve as proof of two returns. Check each direction separately.
        require(run["prior_boot_id"] not in self.starts and returned not in self.returns,
                "reused Ubuntu start or return")
        markers = run["expected_receipts"]
        require(markers and len(set(markers)) == len(markers) and
                self.required <= set(markers), "incomplete receipt list")
        actual = self.observed(markers, data)
        for saved in (live, replay):
            require(saved.keys() == actual.keys() and all(saved[k] is v for k, v in actual.items()),
                    "changed receipt results")
        self.starts.add(run["prior_boot_id"])
        self.returns.add(returned)
        self.recovery = recovery
        self.candidates.add(release)
        absent = [key for key, found in actual.items() if not found]
        if absent:
            self.missing.append(dict(release=release, missing=absent))

    def report(self):
        return dict(candidates=len(self.candidates), recovery=self.recovery, returns=len(self.returns),
                    complete_marker_sets=len(self.returns) - len(self.missing), incomplete=self.missing)


def return_evidence(root):
    """Check the common archive and boot pair before the profile-specific replay."""
    def read(name):
        return json.loads((root / name).read_text())

    run, live, replay = map(read, ("run.json", "live.json", "replay.json"))
    for capture in (live, replay):
        match = capture.get("session_match", {})
        require(match.get("status", "matched") == "matched" and
                isinstance(capture.get("session"), str) and match.get("matches") == [capture["session"]],
                "missing or ambiguous native session")
    session = live["session"]
    require(re.fullmatch(r"session-[0-9a-f]{16}-[0-9a-f]{2}", session) and
            run["model"] == "MacBookPro11,2" and live["changed_host_boot"] is True and
            live["workspace_changes"]["missing"] == live["workspace_changes"]["changed"] == [] and
            live["recovery"]["installed_recovery"] == "verified", "incomplete return")
    for capture, mode in ((live, "live"), (replay, "archive")):
        require(capture["mode"] == mode and capture["session"] == session and
                capture["exit_snapshot"] == "verified" and
                all(capture[k] == run[k] for k in ("release", "source", "model", "workspace_uuid")),
                "wrong session or release")
    folder = root / "return-evidence" / "sessions" / session
    snapshots = live["snapshots"]
    require(snapshots == replay["snapshots"] and set(snapshots) ==
            {"boot.log", "exit.log", "ecam.log", "window.log"}, "inconsistent snapshots")
    logs = {}
    for name, saved in snapshots.items():
        data = (folder / name).read_bytes()
        logs[name] = data
        require(len(data) == saved["bytes"] and hashlib.sha256(data).hexdigest() == saved["sha256"],
                "changed archived " + name)
    service = [read(n) for n in ("host-return.json", "auto-return.json") if (root / n).exists()]
    require(len(service) <= 1, "ambiguous return service evidence")
    before = read("linux-before.json") if (root / "linux-before.json").exists() else None
    after = read("ubuntu-after.json")
    verdict = ubuntu(run, read("ubuntu-before.json"), after, before,
                     service[0] if service else None)
    return folder, run, logs, live, replay, after, verdict


def verify(root, payloads=None):
    folder, run, logs, live, replay, after, verdict = return_evidence(root)
    session = live["session"]
    row = pro112_fence.verify(folder)
    route = "pro112-route:" in run.get("expected_receipts", [])
    seen = any(b"pro112-route:" in logs[name] for name in ("boot.log", "exit.log"))
    require(route == seen, "unexpected or missing route diagnostic")
    if route:
        row["route"] = pro112_route_hold.receipts(logs["boot.log"].decode(), logs["exit.log"].decode())
    require(row["sample"]["session"] == session, "wrong native session")
    if payloads is not None:
        payloads.record(run, after["boot_id"], logs, live["observed_receipts"], replay["observed_receipts"])
    return row, verdict


def audit(roots, archive=None):
    payloads = PayloadAudit(archive) if archive is not None else None
    records, verdicts, gaps, elapsed = [], Counter(), [], []
    for root in roots:
        row, verdict = verify(root, payloads)
        gap, total = timing(row)
        records.append(row)
        verdicts[verdict] += 1
        gaps.append(gap)
        elapsed.append(total)
    result = dict(native=pro112_reset_audit.summarize(records), ubuntu_pci_pairs=len(records),
                  service_receipts=dict(verdicts), last_remapper_read_to_fence_entry_us=[min(gaps), max(gaps)],
                  last_remapper_read_to_exit_check_us=[min(elapsed), max(elapsed)],
                  post_fence_remapper_observed=False, independent_reset_observed=False)
    routes = [r["route"] for r in records if "route" in r]
    if routes:
        result["route_holds"] = routes
    if payloads is not None:
        result["payloads"] = payloads.report()
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", nargs="+", type=Path)
    parser.add_argument("--payloads", type=Path, help="also verify candidate and recovery archives and replay markers")
    args = parser.parse_args()
    print(json.dumps(audit(args.runs, args.payloads), indent=2))
