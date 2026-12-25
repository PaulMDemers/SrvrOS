"""Replay the archived v8 Pro observation offline. No positive grant path."""
import hashlib
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bcm43602_inventory import require
from bcm43602_requesters import baseline
import pro121_efi_agents as agents
import pro121_efi_report as report


def inspect(run):
    def read(name):
        return json.loads((run / f"{name}.json").read_text())

    checkpoint, launch, result = map(read, ("checkpoint", "launch", "return"))
    release = "978769398aff11f4"
    session = "session-0006637913927c58-00"
    for data in (checkpoint, launch, result):
        require(data["release"] == release and data["workspace"] == "8adf57e0"
                and data["git"] == "6a48bc875d2f59fc26ab33fe4977b6038ce8078e",
                "Different Pro observation")
    require(checkpoint["model"] == launch["model"] == "MacBookPro12,1"
            and checkpoint["boot_id"] == launch["boot_id"] and checkpoint["grants"] == 0
            and result["session"] == session and not result["pending"] and result["grants"] == 0,
            "Unmatched Pro launch")
    logs = {name: (run / "evidence" / session / name).read_bytes() for name in report.FILES}
    workspace = read("workspace-after")
    for name, raw in logs.items():
        require(hashlib.sha256(raw).hexdigest() == result["saved"][name]
                == workspace[f"srvros-work/Logs/{session}/{name}"], "Changed archive")
    require(report.verify(session, logs, release) == "consistent", "Incomplete handoff")
    decoded = read("result")
    require(all(agents.decode(raw.decode()) == decoded for raw in logs.values())
            and not decoded["synthetic"] and not decoded["ownership_granted"],
            "Different surveys or unexpected grant")
    routes = decoded["routes"]
    inventory = routes["inventory"]
    expected = baseline()
    require(len(expected) == 26 and routes["efi_only"] == ["00:16.1"]
            and not routes["kernel_only"] and not routes["changed"]
            and set(inventory["kernel"]) == set(expected), "Changed PCI routes")
    for name, row in expected.items():
        for phase in ("efi", "kernel"):
            item = inventory[phase][name]
            require((item["id"], item["cr"]) == (row["id"], row["class_rev"]), name)
    extra = inventory["efi"]["00:16.1"]
    require(not extra["id_read_failed"] and extra["id"] == extra["cr"] == 0xffffffff,
            "Reassess the EFI-only function")
    wake = routes["wake_pair"]
    require(routes["platform_driver"] == dict(matched=1, marker=0, guarded=0, gate=0,
            bar=1, slot=1, passes=2, grants=0) and routes["exit_profile"] == dict(
            platform=0x162b0002, panel_gate=1, aux_gate=1, event_set=1, suppressed=0,
            stops=3, passes=2, grants=0) and not wake["grants"], "Different exit profile")
    for phase in ("efi", "kernel"):
        require(tuple(wake[f"{phase}_{key}"] for key in ("command", "request", "ack", "passes"))
                == (7, 65536, 0, 2), "Changed wake endpoints")
    rows = [
        "pro121-efi-boot: start=44582808100 exit=51466137706 cpu=0 smi=12",
        "pci: devices=26 config=ecam",
        "bcm43602-dma: observed=1 fenced=1 domain_verified=0 live_allowed=0",
        "bcm43602-dma: rid=0300 bridge=00:1c.2 unit=fed91000 other_masters=23",
        "bcm43602-pin: installed=1",
        "bcm43602-engines: complete=1 camera_mmio=0 peer_writes=0",
    ]
    for i in range(2):
        rows.extend([
            f"bcm43602-ahci: sample={i} enabled=1 ports=1 start=1 fis=1 "
            "list_running=1 receive_running=1 issued_or_active=0",
            f"bcm43602-dma: sample={i} gsts=0x0000000041000000 translation=0 root_present=1",
            f"bcm43602-xhci: sample={i} run=0 halted=1 resetting=0 not_ready=0 command_running=0",
            f"bcm43602-hda: sample={i} link=1 corb=0 rirb=0 position=0 streams=8 running=0",
        ])
    for raw in logs.values():
        lines = raw.decode().splitlines()
        for row in rows:
            require(lines.count(row) == 1, f"Missing or repeated {row}")
    # Same endpoints are compatible with several intervening histories.
    # These are synthetic counterexamples, never observations of a callback.
    start = (wake["efi_command"], wake["efi_request"], wake["efi_ack"])
    end = (wake["kernel_command"], wake["kernel_request"], wake["kernel_ack"])
    repeat = (start[0] | 6, *start[1:])
    pulse = (start[0], start[1] | 1, 1)
    histories = [(start,), (start, repeat), (start, pulse, start),
                 (start, repeat, pulse, start, pulse, start)]
    require(all(h[-1] == end for h in histories), "Reassess wake transitions")
    return dict(release=release, session=session, snapshots=len(logs), pci=len(expected),
                efi_only=routes["efi_only"], endpoint_examples=len(histories),
                queue="unmeasured", grants=0, decision="decline before traffic block",
                missing=["continuous runtime firmware, proxy and submission exclusion",
                         "destination protection and in-flight peer drain",
                         "fresh protected baseline and five-engine completion",
                         "independent translation completion"])


if __name__ == "__main__":
    print(json.dumps(inspect(Path(sys.argv[1])), indent=2))
