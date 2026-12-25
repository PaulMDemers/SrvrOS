"""Verify the two boot-CPU passes and decode the status fields for comparison."""
import argparse
import json
from pathlib import Path
import re


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def compare_pair(endpoint):
    raw = Path(__file__).with_name("fixtures").joinpath("pro112-ubuntu-pci-pair.txt").read_text()
    require(raw == "43a014e4\n0134106b\n00000000\n00000400\n00000400\n00000000\n43a014e4\n" * 2,
            "unexpected Ubuntu capture")
    reference = raw.splitlines()
    result = {}
    for off, index in ((0x88, 2), (0xd4, 3)):
        native, ubuntu = endpoint[off], int(reference[index], 16)
        result[hex(off)] = dict(srvros=f"{native:#010x}", ubuntu=f"{ubuntu:#010x}",
                                xor=f"{native ^ ubuntu:#010x}", match=native == ubuntu)
    return result


def verify(boot, final, *, pci_pair=False):
    def rows(text):
        return [s for s in text.splitlines() if s.startswith(("pro112-wlan:", "pro112-ecam:"))]

    lines = rows(boot)
    require(rows(final) == lines + ["pro112-wlan: saving baseline and returning to Ubuntu"], "snapshot continuity")
    require("retina-trial: desktop returned=0" in final, "desktop skip")
    require(len(lines) == (87 if pci_pair else 77) and
            lines[0].startswith("pro112-ecam: state=3 adopted=1 "), "ECAM or count")
    if pci_pair:
        require(lines[0] == "pro112-ecam: state=3 adopted=1 invalidations=39936 vt_d_reads=0 gpu_writes=0",
                "unexpected ECAM profile")
        def sequence(text):
            return [line for line in text.splitlines()
                    if line.startswith(("pro112-wlan:", "pro112-ecam:", "retina-trial: desktop returned="))]

        require(sequence(boot) == lines and sequence(final) == rows(final) + ["retina-trial: desktop returned=0"],
                "return order")
    require(lines[-2:] == ["pro112-wlan: config_stable=1 bars_absent=1",
                           "pro112-wlan: baseline=complete attach=0 BAR_access=0"], "incomplete baseline")
    first = {}
    walks = []
    offsets = {0: [0,8,12,24,32,4,52,64,72,80,128,144,160,164],
               2: [0,8,12,44,16,20,24,28,60,4,52,72,76,88,104,172,180,188,256,260,272]}
    if pci_pair:
        offsets[2].extend([0x88, 0xd4, 0xd4, 0x88, 0])
    i = 1
    for phase in (1, 2):
        for bus, order in offsets.items():
            values = {}
            for off in order:
                prefix = f"pro112-wlan: pass={phase} bus={bus} offset={off:#018x} value="
                require(re.fullmatch(prefix + r"0x[0-9a-f]{16}", lines[i]), "configuration order")
                value = int(lines[i][len(prefix):], 16)
                require(value < 0xffffffff, "unavailable dword")
                require(values.setdefault(off, value) == value, "inconsistent repeated read")
                i += 1
            require(first.setdefault(bus, values) == values, "configuration changed")
        for bar, addr, pages in [(0, 0xa0600000, 8), (2, 0xa0400000, 512)]:
            prefix = f"pro112-wlan: bar={bar} base={addr:#018x} pages={pages} outside_ram=1 absent=1 "
            m = re.fullmatch(prefix + r"tables=([1-9]\d*) leaves=([1-9]\d*) reason=0 level=0", lines[i])
            require(m, "incomplete CPU walk")
            walks.append(tuple(map(int, m.groups())))
            i += 1
    require(len(set(walks)) == 1, "unstable table counts")
    p, e = first[0], first[2]
    require([p[k] for k in (0,8,32)] == [0x8c148086,0x060400d5,0xa060a040] and
            p[24] & 0xffffff == 0x20200, "port routing")
    require([e[k] for k in (0,8,44,16,20,24,28)] ==
            [0x43a014e4,0x02800003,0x0134106b,0xa0600004,0,0xa0400004,0], "card identity or BARs")
    for d, chain in [(p, {64:0x8010,128:0x9005,144:0xa00d,160:1}),
                     (e, {72:0x5801,88:0x6805,104:0xac09,172:0x10,256:1})]:
        require(d[52] & 255 == min(chain) and d[4] & 0x100000 and
                all(d[k] & 65535 == v for k,v in chain.items()), "capability chain")

    def status(d, pm, express, msi):
        return dict(command=hex(d[4] & 65535), status=hex(d[4] >> 16), pmcsr=hex(d[pm] & 65535),
                    device_status=hex(d[express+8] >> 16), link_status=hex(d[express+16] >> 16),
                    msi_enabled=bool(d[msi] & 0x10000), bus_master=bool(d[4] & 4))

    result = {
        "00:1c.2": status(p,164,64,128),
        "02:00.0": dict(status(e,76,172,88), aer_uncorrectable=hex(e[260]),
                        aer_correctable=hex(e[272]), irq_line=e[60] & 255, irq_pin=e[60] >> 8 & 255),
        "tables": walks[0][0], "leaves": walks[0][1], "unmapped_pages": 520,
    }
    if pci_pair:
        require(e[0x68] == 0x0044ac09 and e[0xac] == 0x00020010, "endpoint capability layout")
        result["pci_pair"] = compare_pair(e)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--pci-pair", action="store_true", help="require the standalone pre-attach pair")
    args = parser.parse_args()
    folder = args.folder
    print(json.dumps(verify(*[(folder / n).read_text(errors="replace")
                              for n in ("boot.log", "exit.log")], pci_pair=args.pci_pair), indent=2))
