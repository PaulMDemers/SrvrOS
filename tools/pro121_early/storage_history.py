"""Compare archived EFI PCI client counts with a separate standard Home control."""
import hashlib
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from protection import require, storage_footprint
from inspect_return import agents, report

EFI = {"9a9ff8b93eca054d", "31e3c0c28f2d1ae3", "5c172fe84c007cd5", "d3e0b7da884dba32",
       "f2dc3892a15e3f4d", "dead1bef75231380", "e8a438e8a7b1d305", "978769398aff11f4"}


def read(run, *, home=False):
    result = json.loads((run / "return.json").read_text())
    workspace = json.loads((run / "workspace-after.json").read_text())
    require(result["grants"] == 0 and not result["pending"], "Not a completed return")
    require(("home_session" in result) == home and ("session" in result) != home,
            "Wrong archive profile")
    if home:
        # This was the separately selected Home boot after an incomplete trial.
        session, release, hashes = result["home_session"], result["observed_release"], result["saved"]
        require(result["home_verified"] and not result["efi_receipt"] and
                session == "session-0006636c60f0c703-00" and release == "67797f99737744c2"
                and release != result["release"], "Unexpected Home control")
    else:
        session, release, hashes = result["session"], result["release"], result["saved"]
        require(release in EFI and session.startswith("session-") and Path(session).name == session,
                "Unknown EFI archive")
    logs = {}
    prior = b""
    for name in report.FILES:
        raw = (run / "evidence" / session / name).read_bytes()
        require(hashlib.sha256(raw).hexdigest() == hashes[name] ==
                workspace[f"srvros-work/Logs/{session}/{name}"] and raw.startswith(prior)
                and len(raw) > len(prior), "Changed SSD archive")
        prior = logs[name] = raw
    if not home:
        require(report.verify(session, logs, release) == "consistent", "Incomplete survey")
    for raw in logs.values():
        lines = raw.decode().splitlines()
        if home:
            commands = [line.split() for line in lines if line.startswith("cmdline: ")]
            require(len(commands) == 1 and "srvros.storage=ram" in commands[0]
                    and "srvros.desktop-release="+release in commands[0], "Wrong Home release")
        else:
            survey = agents.decode(raw.decode())
            routes = survey["routes"]
            inventory = routes["inventory"]
            require(not survey["synthetic"] and not survey["ownership_granted"]
                    and all(inventory[p]["04:00.0"]["vendor_device"] == "144d:a801" and
                            inventory[p]["04:00.0"]["pci_class"] == "010601" for p in ("efi", "kernel"))
                    and inventory["efi"]["04:00.0"]["drivers"] == 1
                    and not any(link["parent"] == "04:00.0" for link in routes["links"]),
                    "Reassess the SSD driver association")
        sample = storage_footprint(lines, late=home, first=0x74d06000 if home else 0x74d03000)
    return dict(session=session, release=release, pages=sample["pinned_pages"],
                efi_driver_records=None if home else 1, image=None, grants=0)


def history(control, runs):
    rows = [read(run) for run in runs]
    require(len(rows) == len(EFI) == len({row["session"] for row in rows}) and
            {row["release"] for row in rows} == EFI, "Duplicate or missing EFI run")
    return dict(efi=rows, separate_home=read(control, home=True), authority=False)


if __name__ == "__main__":
    if len(sys.argv) != 10:
        sys.exit("usage: storage_history.py HOME_CONTROL EFI_RUN_1 ... EFI_RUN_8")
    print(json.dumps(history(Path(sys.argv[1]), map(Path, sys.argv[2:])), indent=2))
