"""Negative controls for the Q35 return-boundary replay, using copies of VM logs."""
from copy import deepcopy
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from exit_replay import check_case, verify
from exit_probe import OFFSETS, PRO, observe, require


def rejects(fn, *args):
    try:
        fn(*args)
    except ValueError:
        return
    raise AssertionError("Accepted invalid evidence")


def controls(folder):
    verify(folder)
    rows = json.loads((folder / "result.json").read_text())["q35"]
    good = rows["loader"]
    calls = []
    def read32(offset):
        calls.append(offset)
        return good["words"][len(calls) - 1]
    status, _ = observe(read32, good["identity"], good["root"])
    require(status == PRO and tuple(calls) == OFFSETS * 2, "Wrong read sequence")
    count = 0
    for name, row in rows.items():
        for i in range(30):
            for value in (row["words"][i] ^ 1, 0xffffffff):
                changed = deepcopy(row)
                changed["words"][i] = value
                rejects(check_case, folder / name, changed, name)
                count += 1
    for key, value in (("words", good["words"][:-1]), ("token", "0"*16),
                       ("words", rows["firmware"]["words"]), ("tables_match", False),
                       ("identity", [0, 0, 0]), ("allowed_control", False)):
        rejects(check_case, folder / "loader", dict(good, **{key: value}), "loader")
    # Matching endpoints and even a matching sample cannot rule out a gap.
    for k in ("efi", "exit", "kernel"):
        require(rows["transient"][k] == good[k], "Transient control lost")
    require(good["commands"] != rows["transient"]["commands"] and
            good["commands"] == rows["firmware"]["commands"] == rows["split"]["commands"],
            "Wrong fixture histories")
    with tempfile.TemporaryDirectory() as tmp:
        case = Path(tmp)
        for name in ("loader", "retry"):
            logs = {k: (folder / name / k).read_text() for k in ("debug", "exit.log", "trace")}
            for k, text in logs.items():
                (case / k).write_text(text)
            check_case(case, rows[name], name)
            faults = [
                ("debug", logs["debug"] * 2),
                ("exit.log", logs["exit.log"].replace("status=0", "status=1")),
                ("exit.log", logs["exit.log"].replace("exit-notify", "missing")),
                ("trace", logs["trace"].replace("vtd_reg_read addr 0x1c", "vtd_reg_read addr 0x18", 1)),
            ]
            if name == "retry":
                faults.append(("exit.log", logs["exit.log"].replace("exit-retry", "missing")))
            else:
                for other in ("firmware", "split", "transient"):
                    faults.append(("trace", (folder / other / "trace").read_text()))
            for k, broken in faults:
                (case / k).write_text(broken)
                rejects(check_case, case, rows[name], name)
                (case / k).write_text(logs[k])
    print(f"PASS {count} single-read faults, 6 receipt faults and 12 log faults rejected")


if __name__ == "__main__":
    controls(Path(sys.argv[1]))
