"""Reject altered copies of the source-loader evidence without running another guest."""
from copy import deepcopy
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from verify import verify_case


def controls(folder):
    case = folder / "loader"
    layout = json.loads((folder / "layout.json").read_text())
    row = json.loads((case / "row.json").read_text())
    verify_case(case, layout, row)
    count = 0

    def reject(path, changed):
        nonlocal count
        try:
            verify_case(path, layout, changed)
        except ValueError:
            count += 1
            return
        raise AssertionError("Accepted damaged evidence")

    for key in ("receipt", "words"):
        for i in range(len(row[key])):
            changed = deepcopy(row)
            changed[key][i] ^= 1
            reject(case, changed)

    with tempfile.TemporaryDirectory() as tmp:
        copy = Path(tmp) / "loader"
        copy.mkdir()
        for name in ("debug", "exit.log", "trace"):
            (copy / name).write_bytes((case / name).read_bytes())
        verify_case(copy, layout, row)
        for name, marker in (("debug", "pro121-loader "), ("exit.log", "alias verified "),
                             ("exit.log", "probe returned "), ("trace", "vtd_reg_write_gcmd ")):
            lines = (case / name).read_text().splitlines(keepends=True)
            line = next(s for s in lines if s.startswith(marker))
            lines.remove(line)
            (copy / name).write_text("".join(lines))
            reject(copy, row)
            (copy / name).write_bytes((case / name).read_bytes())
    print(f"PASS {count} altered observations, receipts and logs rejected")


if __name__ == "__main__":
    controls(Path(sys.argv[1]))
