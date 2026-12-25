"""Compare the two PCI scan boundaries. Differences are observations, not refusals."""
import json
from pathlib import Path
import re
import sys

from pro112_wlan import require, verify


def compare(boot, final):
    def rows(text):
        return [s for s in text.splitlines() if s.startswith("pro112-aer")]

    lines = rows(boot)
    require(lines and lines == rows(final), "missing or inconsistent error evidence")
    it = iter(lines)

    def values(prefix, fields):
        line = next(it, "")
        pattern = prefix + "".join(" " + key + r"=(0x[0-9a-f]{16})" for key in fields)
        match = re.fullmatch(pattern, line)
        require(match, "unexpected AER record " + line)
        result = dict(zip(fields, (int(v, 16) for v in match.groups())))
        require(all(v < 0xffffffff for v in result.values()), "invalid register value")
        return result

    results = {}
    for phase in range(2):
        for bus, name in [(0, "00:1c.2"), (2, "02:00.0")]:
            line = next(it, "")
            m = re.fullmatch(f"pro112-aer: after={phase} bus={bus}" +
                             r" command=(0x[0-9a-f]{16}) device=(0x[0-9a-f]{16}) link=(0x[0-9a-f]{16}) header=(0x[0-9a-f]{16}) extended=([01])", line)
            require(m, "missing or reordered PCI sample")
            data = dict(zip(("command", "device", "link", "header"), (int(v,16) for v in m.groups()[:4])))
            require(all(v < 0xffffffff for v in data.values()) and data["command"] & 0x100000, "PCI fields")
            extended = m[5] == "1"
            require(extended == (data["header"] & 65535 == 1) and (extended or not bus), "AER header")
            if extended:
                require(data["header"] & 0xf0000, "AER version")
                data.update(values("pro112-aer-errors:", ("ue","mask","severity","ce","ce_mask","control")))
                if not bus:
                    root = values("pro112-aer-root:", ("command","status","source"))
                    data.update({"root_"+k:v for k,v in root.items()})
            result = results.setdefault(name, {})
            result["after" if phase else "before"] = {k:hex(v) for k,v in data.items()}
            if phase:
                a, b = result["before"], result["after"]
                result["changed"] = sorted(k for k in a.keys() | b.keys() if a.get(k) != b.get(k))
    require(list(it) == ["pro112-aer-end: before=1 after=1 writes=0"], "incomplete capture")
    return results


if __name__ == "__main__":
    folder = Path(sys.argv[1])
    logs = [(folder/n).read_text(errors="replace") for n in ("boot.log","exit.log")]
    print(json.dumps(dict(boundaries=compare(*logs), baseline=verify(*logs)), indent=2))
