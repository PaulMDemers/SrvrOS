"""Decode one attended MacBookPro12,1 inventory log offline."""
import argparse
import json
from pathlib import Path
import re

from hardware_desktop import session_releases

REQUIRED = {0x800: "ChipCommon", 0x812: "D11", 0x83c: "PCIe2", 0x83e: "ARM CR4"}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def components(words):
    cores = []
    stream = iter(words)
    def take():
        word = next(stream, None)
        require(word is not None, "truncated descriptor")
        return word

    while True:
        word = take()
        if word == 15:
            require(next(stream, None) is None, "trailing ROM data")
            break
        tag = word & 15
        if tag == 1:
            second = take()
            require(second & 15 == 1, "invalid component pair")
            core = (word >> 8) & 0xfff
            cores.append(dict(id=hex(core), name=REQUIRED.get(core), revision=second >> 24, regions=[]))
        elif tag == 3 and cores:
            continue  # master port
        elif tag in (5, 13) and cores:
            base = word & 0xfffff000
            if word & 8:
                base |= take() << 32
            size = 4096 << ((word >> 4) & 3)
            if word & 0x30 == 0x30:
                descriptor = take()
                size = descriptor & 0xfffff000
                if descriptor & 8:
                    size |= take() << 32
            require(size and base + size <= 1 << 64, "invalid ROM extent")
            cores[-1]["regions"].append(dict(base=hex(base), size=size, port=(word >> 8) & 15,
                                              kind=("slave", "bridge", "swrap", "mwrap")[(word >> 6) & 3]))
        else:
            raise ValueError(f"unsupported ROM word {word:#x}")
    for core, name in REQUIRED.items():
        require(any(c["id"] == hex(core) and any(r["kind"] == "slave" for r in c["regions"])
                    for c in cores), f"missing {name} slave region")
    return cores


def ram_windows(cores):
    cpu = [c for c in cores if c["id"] == "0x83e"]
    require(len(cpu) == 1 and cpu[0]["revision"] == 7, "unexpected CR4")
    regions = [(int(r["base"], 16), r["size"]) for r in cpu[0]["regions"]
               if r["kind"] == "slave" and r["port"] == 1]
    require(regions == [(0, 0xa0000), (0x180000, 0x80000), (0x200000, 0x70000)],
            "unexpected CR4 memory windows")
    return dict(base=regions[1][0], end=sum(regions[2]), bytes=regions[1][1]+regions[2][1])


def layout(lines, cores):
    def fields(pattern, line):
        record = re.fullmatch(pattern, line)
        require(record, "invalid layout record")
        values = [int(v, 0) for v in record.groups()]
        require(all(0 <= v < 0xffffffff for v in values), "invalid register")
        return values

    windows = ram_windows(cores)
    require(len(lines) >= 3, "missing layout evidence")
    cc, srom = fields(r"bcm43602-layout: cc=(0x[0-9a-f]+) srom=(0x[0-9a-f]+)", lines[0])
    cap, saved, count = fields(r"bcm43602-layout: cap=(0x[0-9a-f]+) saved=(0x[0-9a-f]+) banks=(\d+)", lines[1])
    require(count == (cap & 15) + ((cap >> 4) & 15) and 8 <= count <= 30 and saved < count
            and len(lines) == count + 3, "inconsistent bank count")
    banks = []
    for i, line in enumerate(lines[2:-1]):
        info, = fields(rf"bcm43602-bank: index={i} info=(0x[0-9a-f]+)", line)
        banks.append(((info & 127)+1) * (1024 if info & 512 else 8192))
    reads, total = fields(r"bcm43602-layout: reads=(\d+) bytes=(\d+) bank_restored=1", lines[-1])
    require(reads == 2*count and total == sum(banks) == windows["bytes"], "RAM size mismatch")
    return dict(windows, bank_bytes=banks, cc=hex(cc), srom=hex(srom),
                srom_present=bool(srom & 1), otp_present=bool(srom & 32))


def startup_reply(records, ram):
    require(len(records) == 2 and records[1] ==
            "bcm43602-fw: phase=7 ready=1 stopped=1 radio_reset=1 clean=1",
            "incomplete station response or teardown")
    response = re.fullmatch(r"bcm43602-fw: polls=(\d+) shared=(0x[0-9a-f]+) flags=(0x[0-9a-f]+)"
                            r" htod=(0x[0-9a-f]+) dtoh=(0x[0-9a-f]+) rings=(0x[0-9a-f]+) stable=1", records[0])
    require(response, "missing stable shared header")
    polls, shared, flags, htod, dtoh, rings = [int(x, 0) for x in response.groups()]
    require(1 <= polls <= 100 and flags <= 0xffffffff and 5 <= flags & 255 <= 7, "bad protocol or timing")
    for addr, size in ((shared, 76), (htod, 4), (dtoh, 4), (rings, 52)):
        require(addr % 4 == 0 and ram["base"] <= addr <= ram["end"]-4-size, "invalid firmware pointer")
    require(htod != dtoh and rings != shared, "aliased firmware pointers")
    return dict(shared=hex(shared), flags=hex(flags), version=flags & 255, htod=hex(htod),
                dtoh=hex(dtoh), rings=hex(rings), polls=polls, stopped=True)


def ring_exchange(records, startup, ram):
    require(len(records) == 9, "missing v5 ring or mailbox records")
    require([int(startup[key], 16) for key in ("shared", "flags", "htod", "dtoh", "rings")] ==
            [0x1de30c, 0x20005, 0x269ff8, 0x269ffc, 0x269b88], "unexpected v5 firmware layout")
    table = re.fullmatch(r"bcm43602-msg: table=(0x[0-9a-f]+) sw=(0x[0-9a-f]+) sr=(0x[0-9a-f]+)"
                         r" cw=(0x[0-9a-f]+) cr=(0x[0-9a-f]+) submissions=(\d+)", records[0])
    require(table, "invalid ring table")
    base, sw, sr, cw, cr, count = [int(v, 0) for v in table.groups()]
    require(2 <= count <= 514, "invalid v5 submission count")
    spans = [(0x1de30c, 76), (0x269ff8, 8), (0x269b88, 56), (base, 80),
             (sw, count*4), (sr, count*4), (cw, 12), (cr, 12)]
    end = ram["base"]
    for addr, length in sorted(spans):
        require(addr % 4 == 0 and addr >= end and addr+length <= ram["end"]-4, "aliased or invalid ring span")
        end = addr+length
    queues = []
    roles = ["control submission", "receive posting", "control completion", "transmit completion", "receive completion"]
    for i, role in enumerate(roles):
        q = re.fullmatch(rf"bcm43602-queue: id={i} tag=(0x[0-9a-f]+) geometry=(0x[0-9a-f]+) write=0 read=0",
                         records[i+1])
        require(q and max(int(v, 16) for v in q.groups()) < 0xffffffff, f"invalid or active queue {i}")
        w, r, slot = (sw, sr, i) if i < 2 else (cw, cr, i-2)
        queues.append(dict(role=role, descriptor=hex(base+i*16), write_index=hex(w+slot*4),
                           read_index=hex(r+slot*4), tag=q[1], geometry=q[2]))
    require(re.fullmatch(r"bcm43602-msg: before_tx=0x0+ before_rx=0x0+", records[6]), "mailbox already occupied")
    ack = re.fullmatch(r"bcm43602-msg: polls=(\d+) tx=0x0+ rx=0x0*1 ack=1", records[7])
    require(ack and 1 <= int(ack[1]) <= 100 and
            records[8] == "bcm43602-msg: bound=1 shutdown_ack=1 fenced=1", "missing fenced mailbox acknowledgment")
    return dict(submissions=count, flow_slots=count-2, completions=3, queues=queues,
                shutdown_ack=True, polls=int(ack[1]), bus_master=False)


def isolation_observation(lines, release):
    # These records can establish lack of protection, never authority to submit.
    gap = r"bcm43602-dma: gap_begin=0x0*fed20000 gap_end=0x0*ffd70000"
    if len(lines) == 7:
        require(re.fullmatch(gap, lines[0]) and lines[-2] == lines[0], "unexpected DRHD gap")
        lines = lines[1:-2] + lines[-1:]
    require(len(lines) == 5, "incomplete or mixed isolation evidence")
    route = re.fullmatch(r"bcm43602-dma: rid=0300 bridge=00:1c\.2 unit=fed91000 other_masters=(\d+)", lines[0])
    require(route and int(route[1]) < 127, "unexpected requester or remapper")
    samples = []
    for i in range(2):
        m = re.fullmatch(rf"bcm43602-dma: sample={i} gsts=(0x[0-9a-f]+) translation=([01]) root_present=([01])", lines[i+1])
        require(m and int(m[1], 16) < 0xffffffff and int(m[1], 16) >> 31 == int(m[2]),
                "invalid translation status")
        samples.append(m.groups())
    require(samples[0] == samples[1], "remapper changed")
    require(lines[3:] == ["bcm43602-dma: unmapped=1",
            "bcm43602-dma: observed=1 fenced=1 domain_verified=0 live_allowed=0"], "unverified teardown or DMA fence")
    status, enabled, root = samples[0]
    return dict(release=release, requester="0000:03:00.0", unit="0xfed91000",
                other_masters=int(route[1]), gsts=hex(int(status, 16)), translation=enabled=="1",
                root_present=root=="1", domain_verified=False, live_allowed=False)


def inventory(text, release, require_layout=False, require_startup=False, require_copy=False, require_rings=False, require_control=False, require_isolation=False, require_requesters=False, require_engines=False, require_ssd=False, require_pins=False):
    require_ssd = require_ssd or require_pins
    require_engines = require_engines or require_ssd
    require(session_releases(text) == [release], "wrong or ambiguous release")
    options = [line.split() for line in text.splitlines() if line.startswith("cmdline: ")]
    require(len(options) == 1 and {"srvros.bcm43602=inventory", "srvros.desktop=trial",
            "srvros.desktop-release=" + release}.issubset(options[0]), "wrong boot profile")
    lines = [line for line in text.splitlines() if line.startswith("bcm43602")]
    dma = [v for v in options[0] if v.startswith("srvros.bcm43602-dma=")]
    if dma or require_isolation or require_requesters or require_engines:
        engines = dma == ["srvros.bcm43602-dma=engines"]
        require(engines or not require_engines, "engine profile required")
        peers = engines or dma == ["srvros.bcm43602-dma=requesters"]
        require(peers or not require_requesters, "requester profile required")
        mode = "engines" if engines else "requesters" if peers else "observe"
        require([v for v in options[0] if v.startswith("srvros.bcm43602")] ==
                ["srvros.bcm43602=inventory", "srvros.bcm43602-dma=" + mode] and
                not any((require_layout, require_startup, require_copy, require_rings, require_control)),
                "expected only the isolation profile")
        if peers:
            from bcm43602_requesters import decode
            start = next((i for i, line in enumerate(lines) if line.startswith("bcm43602-peer:")), len(lines))
            if engines:
                from bcm43602_engines import decode as engine_decode, decode_ssd
                ssd = [line for line in lines if line.startswith("bcm43602-ssd:")]
                pins = [line for line in lines if line.startswith("bcm43602-pin:")]
                if pins or require_pins:
                    require(pins == ["bcm43602-pin: installed=1", "bcm43602-pin: held=1"]
                            and len(ssd) == 5 and lines[-3:-1] == [ssd[-1], pins[1]]
                            and lines.index(pins[0]) == lines.index(ssd[2])+1,
                            "Missing or misplaced SSD reservation")
                    lines = [line for line in lines if line not in pins]
                    start -= 1
                if ssd or require_ssd:
                    anchor = "bcm43602-engine: rid=1024 sampled=1 unmapped=1"
                    require(len(ssd) == 5 and lines.count(anchor) == 1, "Incomplete SSD audit")
                    at = lines.index(anchor) + 1
                    require(lines[at:at+3] == ssd[:3] and lines[-3:-1] == ssd[3:], "SSD observations out of order")
                    lines = [line for line in lines if not line.startswith("bcm43602-ssd:")]
                    start -= 3
                first = next((i for i, line in enumerate(lines) if line.startswith("bcm43602-engine:")), len(lines))
                require(first < start < len(lines)-2 and "srvros.storage=ram" in options[0], "Missing RAM engine audit")
                result = isolation_observation(lines[:first], release)
                result["requesters"] = decode(lines[start:-2] + lines[-1:], result["other_masters"])
                result["audit"] = engine_decode(lines[first:start], lines[-2], result["requesters"]["functions"])
                if ssd:
                    report = result["ssd"] = decode_ssd(ssd, result)
                    if pins:
                        require(not report["same_page"] and not report["overlap"], "Expected distinct SSD pages")
                        for key in ("command_list", "received_fis"):
                            row = report[key]
                            require(row["page"] != "0x0" and row["memory"] == "bootloader reclaimable"
                                    and row["early_tag"] == row["late_tag"] == "reserved"
                                    and row["census_match"] == "none", "Inconsistent SSD reservation")
                        report["pinned_pages"] = 2
            else:
                result = isolation_observation(lines[:start], release)
                result["requesters"] = decode(lines[start:], result["other_masters"])
            return result
        return isolation_observation(lines, release)
    modes = [v.split("=", 1)[1] for v in options[0] if v.startswith("srvros.bcm43602-layout=")]
    require(modes in ([], ["trial"], ["halted"]), "ambiguous layout profile")
    fw = [v for v in options[0] if v.startswith("srvros.bcm43602-fw=")]
    copy = fw == ["srvros.bcm43602-fw=copy"]
    start = fw == ["srvros.bcm43602-fw=start"]
    control = fw == ["srvros.bcm43602-fw=control"]
    require(control or not require_control, "control profile required")
    rings = control or fw == ["srvros.bcm43602-fw=rings"]
    require(rings or not require_rings, "rings profile required")
    require(not fw or ((copy or start or rings) and not modes), "ambiguous firmware profile")
    require(start or rings or not require_startup, "station startup profile required")
    require(copy or not require_copy, "upload-only profile required")
    trial = bool(modes or fw)
    halted = bool(fw) or modes == ["halted"]
    require(trial or not require_layout, "layout profile required")
    extra = []
    if trial:
        extra = [line for line in lines if line.startswith(("bcm43602-layout:", "bcm43602-bank:", "bcm43602-cr4:", "bcm43602-fw:", "bcm43602-copy:", "bcm43602-msg:", "bcm43602-queue:", "bcm43602-control:"))]
        require(lines[1:1+len(extra)] == extra, "out-of-order layout evidence")
        del lines[1:1+len(extra)]
    require(len(lines) >= 6 and lines[-1] == "bcm43602: captured=1 restored=1 fenced=1 unmapped=1",
            "incomplete capture or cleanup")
    endpoint = re.fullmatch(r"bcm43602: subsystem=(0x[\da-f]+) bar0=(0x[\da-f]+) bar2=(0x[\da-f]+)"
                            r" command=0x[\da-f]+ pm=0x[\da-f]+ window=0x[\da-f]+ link=0x[\da-f]+", lines[0])
    require(endpoint and [int(x, 16) for x in endpoint.groups()] == [0x0133106b, 0xc1400004, 0xc1000004],
            "unexpected endpoint")
    header = re.fullmatch(r"bcm43602: chip=(0x[\da-f]+) erom=(0x[\da-f]+) words=(\d+)", lines[1])
    require(header, "invalid chip record")
    chip, rom, count = (int(x, 0) for x in header.groups())
    require(chip & 0xf00fffff == 0x10010000 | 43602 and rom & 0xfff00fff == 0x18100000
            and max(chip, rom) <= 0xffffffff, "wrong chip or ROM")
    require(count == len(lines)-3 and count <= 512, "invalid word count")
    words = []
    for i, line in enumerate(lines[2:-1]):
        record = re.fullmatch(rf"bcm43602-rom: index={i} word=(0x[0-9a-f]+)", line)
        require(record and int(record[1], 16) < 0xffffffff, f"bad ROM record {i}")
        words.append(int(record[1], 16))
    result = dict(release=release, chip=hex(chip), rom=hex(rom), cores=components(words))
    if trial:
        require(chip == 0x1601aa52 and rom == 0x1810b000 and count == 81, "unexpected layout target")
        if halted:
            require(len(extra) >= 5 and extra[-1] == "bcm43602-cr4: released=1 restored=1",
                    "CR4 restoration unverified")
            wrapper = re.fullmatch(r"bcm43602-cr4: control=(0x[0-9a-f]+) reset=(0x[0-9a-f]+) status=(0x[0-9a-f]+)", extra[1])
            require(wrapper and int(wrapper[1], 16) & ~0x23 == 0 and
                    int(wrapper[2], 16) == 1 and int(wrapper[3], 16) == 0, "unexpected CR4 state")
            result["cr4"] = dict(initial_control=wrapper[1], initial_reset=True, restored=True)
            extra = extra[:1] + extra[2:-1]
        if fw:
            count = 13 if control else 11 if rings else 1 if copy else 2
            reply = extra[-count:]
            if control:
                require(len(reply) == 13 and reply[7] ==
                        "bcm43602-control: pages=4 depth=64 tx=40 rx=24 bytes=4 echo=1 withdrawn=1 published=0"
                        and reply[11] == "bcm43602-control: intact=1 scrubbed=1 freed=1", "control teardown incomplete")
                reply = reply[:7] + reply[8:11] + reply[12:]
            extra = extra[:-count]
        result["layout"] = layout(extra, result["cores"])
        if fw:
            ram = result["layout"]
            require(ram["cc"] == "0x58680009" and ram["srom"] == "0x25" and
                    ram["bank_bytes"] == [131072]*5 + [98304, 131072, 98304], "board profile mismatch")
            if copy:
                require(reply == ["bcm43602-copy: phase=3 verified=1 stopped=1 radio_reset=1 clean=1"],
                        "incomplete upload or teardown")
                result["copy_verified"] = True
            else:
                result["startup"] = startup_reply([reply[0], reply[-1]] if rings else reply, ram)
                if rings:
                    result["messaging"] = ring_exchange(reply[1:-1], result["startup"], ram)
                    if control:
                        msg = result["messaging"]
                        qs = msg["queues"]
                        require(msg["submissions"] == 42 and qs[0]["descriptor"] == "0x269bc0" and
                                [qs[i][k] for i in (0, 2) for k in ("write_index", "read_index")] ==
                                ["0x269e90", "0x269f38", "0x269fe0", "0x269fec"] and
                                all(int(q[k], 16) == 0 for q in qs for k in ("tag", "geometry")),
                                "unexpected control layout")
                        result["control"] = dict(pages=4, published=False, withdrawn=True, scrubbed=True, freed=True)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--release", required=True)
    parser.add_argument("--require-layout", action="store_true")
    parser.add_argument("--require-startup", action="store_true")
    parser.add_argument("--require-copy", action="store_true")
    parser.add_argument("--require-pins", action="store_true")
    parser.add_argument("--require-ssd", action="store_true")
    parser.add_argument("--require-engines", action="store_true")
    parser.add_argument("--require-requesters", action="store_true")
    parser.add_argument("--require-isolation", action="store_true")
    parser.add_argument("--require-control", action="store_true")
    parser.add_argument("--require-rings", action="store_true")
    args = parser.parse_args()
    try:
        print(json.dumps(inventory(args.log.read_text(), args.release, args.require_layout, args.require_startup, args.require_copy, args.require_rings, args.require_control, args.require_isolation, args.require_requesters, args.require_engines, args.require_ssd, args.require_pins), indent=2))
    except ValueError as exc:
        parser.error(str(exc))
