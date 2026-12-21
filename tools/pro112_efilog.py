"""Compare pre-Limine AER and post-fence headers without dating the error."""
import json
from pathlib import Path
import re
import sys

import pro112_aer_header as header
import pro112_aerlog
from pro112_binding import require


def paired(boot, final):
    def rows(text):
        lines = [s for s in text.splitlines() if s.startswith(
            ("pro112-handoff: phase=0", "pro112-efilog", "pro112-efipci:", "pro112-tlp: copy=0"))]
        require(len(lines) == 6 and lines[0].startswith("pro112-handoff: phase=0 ") and
                lines[4].startswith("pro112-efipci: release=") and lines[5].startswith("pro112-tlp: copy=0 "),
                "missing or misplaced EFI comparison")
        return lines[1:4], lines[5]

    early, late = rows(boot)
    require((early, late) == rows(final), "comparison changed at exit")
    pattern = "pro112-efilog: complete=1" + "".join(
        f" {key}=(0x[0-9a-f]{{16}})" for key in ("before", "between", "after"))
    match = re.fullmatch(pattern + " writes=0 attach=0", early[0])
    require(match and len(set(match.groups())) == 1, "incomplete or changing window")
    selector = header.dword(int(match[1], 16))
    require(not selector & 4095, "unaligned window")
    copies = []
    for i, line in enumerate(early[1:]):
        pattern = f"pro112-efilog: copy={i}" + "".join(f" dw{j}=(0x[0-9a-f]{{16}})" for j in range(4))
        match = re.fullmatch(pattern, line)
        require(match, "invalid EFI header")
        copies.append([int(v, 16) for v in match.groups()])
    require(copies[0] == copies[1], "unstable EFI header")
    return dict(selector=hex(selector), d11_at_checkpoint=selector == 0x18001000,
                decoded=header.decode(copies[0]), freshness_proven=False,
                matches_fenced=early[1] == late.replace("pro112-tlp:", "pro112-efilog:"))


def verify(folder, release):
    result = pro112_aerlog.verify(folder, release)
    result["pre_limine"] = paired(*[(folder / name).read_text() for name in ("boot.log", "exit.log")])
    return result


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1]), sys.argv[2]), indent=2))
