"""Air7,1 observer. Advertised latency and link configuration are not residency."""
import re

# Five physical connections, including the two hops to the Thunderbolt NHI.
PAIRS = {"camera": (225, 512), "wifi": (226, 768), "nvme": (229, 1024),
         "thunderbolt": (228, 1280), "nhi": (1536, 1792)}
BRIDGES = {224, 225, 226, 228, 229, 1280, 1536, 1560, 1568, 1576, 1584}


def numbers(pattern, line):
    match = re.fullmatch(pattern, line)
    if not match:
        raise ValueError("Malformed Air7,1 constraint evidence")
    values = tuple(map(int, match.groups()))
    if max(values) >= 0xffffffff:
        raise ValueError("Invalid constraint register")
    return values


def port(line, sample):
    bdf, device, cap, link, buses = numbers(
        r"air71-pcie: bdf=(\d{1,4}) dev=(\d{1,10}) cap=(\d{1,10}) link=(\d{1,10}) buses=(\d{1,8})", line)
    width = link >> 20 & 63
    speed = link >> 16 & 15
    if (bdf != sample["bdf"] or link & 3 != sample["aspm"] or link >> 16 == 65535
            or not cap & 15 or not cap >> 4 & 63 or width > (cap >> 4 & 63)
            or speed > (cap & 15) or buses > 0xffffff):
        raise ValueError("Inconsistent PCIe link or capability")
    if bdf in BRIDGES:
        if buses & 255 != bdf >> 8 or not 0 < (buses >> 8 & 255) <= buses >> 16:
            raise ValueError("Unexpected PCI bridge routing")
    elif buses:
        raise ValueError("Endpoint reported a bridge")
    return dict(**sample, link_registers=[device, cap, link, buses], speed=speed, width=width,
                training=bool(link & 1 << 27), active=bool(link & 1 << 29) if cap & 1 << 20 else None,
                clock_pm_supported=bool(cap & 1 << 18), clock_pm_enabled=bool(link & 256),
                common_clock=bool(link & 64), l1_supported=bool(cap & 2048),
                l1_enabled=bool(link & 2), l1_exit_code=cap >> 15 & 7,
                acceptable_l1_code=device >> 9 & 7 if bdf not in BRIDGES else None)


def pair(ports, ends):
    a, b = (ports[k] for k in ends)
    if (a["link_registers"][3] >> 8 & 255) != b["bdf"] >> 8:
        raise ValueError("Unexpected downstream bus")
    # Compare the two advertised exit bounds against the leaf's L1
    # tolerance. Linux drivers/pci/pcie/aspm.c accounts for one extra
    # microsecond per intervening switch. Code 7 has no finite bound.
    switch = ends == PAIRS["thunderbolt"]
    leaf = ports[1792] if switch else b
    exit_code = max(a["l1_exit_code"], b["l1_exit_code"])
    allowed = leaf["acceptable_l1_code"]
    limit = None if allowed == 7 else 1 << allowed
    bound = None if exit_code == 7 else (1 << exit_code) + int(switch)
    return dict(ends=list(ends), exit_bound_us=bound, endpoint_limit_us=limit,
                exceeds_limit=None if bound is None or limit is None else bound > limit, l1_supported=a["l1_supported"] and b["l1_supported"],
                l1_enabled=a["l1_enabled"] and b["l1_enabled"],
                matched=bool(a["width"] and a["speed"] and a["width"] == b["width"]
                             and a["speed"] == b["speed"] and not a["training"] and not b["training"]
                             and a["active"] is not False))


def constraints_result(data, latency, require_wm=False):
    tags = ("air71-pcie:", "air71-pipe:", "air71-panel-power:", "air71-wm:", "ap-latency:")
    def capture(name):
        return [s for s in data[name].decode(errors="replace").splitlines() if s.startswith(tags)]
    rows = capture("boot.log")
    if rows != capture("exit.log"):
        raise ValueError("Conflicting Air7,1 constraint evidence")
    rows = [s for s in rows if not s.startswith("ap-latency:")]
    wm = require_wm or any(s.startswith("air71-wm:") for s in rows)
    if len(rows) != (68 if wm else 66) or not latency or len(latency["points"]) != 4:
        raise ValueError("Incomplete Air7,1 constraint samples")
    points = []
    for i, sample in enumerate(latency["points"]):
        frame, plane = numbers(rf"air71-pipe: after={sample['after']} frame=(\d{{1,10}}) plane=(\d{{1,10}})",
                               rows[16*i])
        if plane != 0x98000400 or len(sample["devices"]) != 17:
            raise ValueError("Unexpected Air7,1 panel or device count")
        ports = {dev["bdf"]: port(rows[16*i+j], dev)
                 for j, dev in enumerate(sample["devices"][2:], 1)}
        links = {name: pair(ports, ends) for name, ends in PAIRS.items()}
        delta = (frame - points[-1]["frame"]) & 0xffffffff if points else None
        points.append(dict(after=sample["after"], us=sample["us"], frame=frame, frame_delta=delta,
                           ports=list(ports.values()), links=links))
    panel = []
    for n, line in enumerate(rows[64::2 if wm else 1]):
        values = numbers(rf"air71-panel-power: n={n} us=(\d{{1,5}}) wells=" +
                         r"(\d+),(\d+),(\d+),(\d+) lp=(\d+),(\d+),(\d+) psr=(\d+),(\d+) retired=3", line)
        us, wells, lp, ctl, status = values[0], values[1:5], values[5:8], values[8], values[9]
        if us >= 50000 or (n and us < panel[0]["us"] + 20000) or not all(w & 1 << 30 for w in wells):
            raise ValueError("Invalid display power or sampling time")
        panel.append(dict(us=us, wells=wells, requests=[bool(w >> 31) for w in wells],
                          watermarks=lp, enabled=[bool(w >> 31) for w in lp],
                          psr_control=ctl, psr_status=status, psr_enabled=bool(ctl >> 31),
                          psr_state=status >> 29))
        if wm:
            values = numbers(rf"air71-wm: n={n} wm0=(\d+),(\d+),(\d+) sprite=(\d+),(\d+),(\d+) misc=(\d+)",
                             rows[65+2*n])
            panel[-1]["watermark_config"] = dict(
                wm0=[dict(primary=v >> 16, sprite=(v >> 8) & 255, cursor=v & 255) for v in values[:3]],
                lp_sprite=[v & 2047 for v in values[3:6]], misc=values[6],
                partition_5_6=bool(values[6] & 1), raw=values,
                well_requests=dict(zip(("bios", "driver", "kvmr", "debug"), panel[-1]["requests"])))
    if wm and panel[0]["watermark_config"] != panel[1]["watermark_config"]:
        raise ValueError("Unstable Air7,1 watermark configuration")
    return dict(boundaries=points, post_handback=panel, live_ltr="unknown", link_residency="unknown")
