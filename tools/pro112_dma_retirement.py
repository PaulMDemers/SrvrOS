"""Compare adjacent witnessed Pro11,2 stop and DMA returns offline."""
import argparse
import json
from pathlib import Path

from pro112_binding import require
from pro112_peer import translation
from pro112_peer_release import USB, review


def remapper(observation):
    # Decode each raw bracket independently. CAP[55:54] advertises
    # read/write drain support. No completion is sampled by this recipe.
    sample = observation["sample"]
    rows = sample["raw_samples"]
    require(observation["unit"] == "0xfed91000" and len(rows) == 2 and rows[0] == rows[1],
            "changed remapper or sample")
    for row in rows:
        decoded, isolation = translation(row)
        require(decoded == sample["include_all"] and
                isolation == observation["dma_isolation"] == "translation_disabled_at_samples",
                "inconsistent translation sample")
    status = decoded["sampled_status"]
    require(not status["queued_invalidation_enabled"] and not status["interrupt_remapping_enabled"]
            and not decoded["ownership"] and not decoded["register_writes_authorized"],
            "unexpected remapper state")
    return decoded["raw"]


def compare(stop, dma):
    first, last = stop["run"], dma["run"]
    require(stop["after"] == dma["before"] and
            stop["after"]["boot"] == last["prior_boot_id"] and
            len({first["prior_boot_id"], last["prior_boot_id"], dma["after"]["boot"]}) == 3,
            "not adjacent Ubuntu returns")
    require(first["release"] != last["release"] and all(first[k] == last[k] for k in
            ("workspace_uuid", "recovery_release", "recovery_manifest_sha256")),
            "reused candidate or changed recovery")
    a, b = stop["report"], dma["report"]
    prior, current = a["terminal"], b["terminal"]
    x, y = prior["witness"], current["witness"]
    require("drain_check" not in dma["observation"] and
            "usb_dma" not in x and "usb_dma" in y and x["session"] != y["session"]
            and prior["usb_bus_master_enabled"] and not current["usb_bus_master_enabled"],
            "expected separate stop and DMA witnesses")
    require({k: v for k, v in a.items() if k != "terminal"} ==
            {k: v for k, v in b.items() if k != "terminal"} and
            prior["ubuntu_groups"] == current["ubuntu_groups"], "changed peer obligations")
    before, after = stop["observation"], dma["observation"]
    require(before["usb_plan"] == after["usb_plan"] and
            [p["devices"] for p in before["census"]["phases"]] ==
            [p["devices"] for p in after["census"]["phases"]], "changed plan or PCI census")
    raw = remapper(before)
    require(raw == remapper(after), "different remapper samples across boots")
    enabled = {n for n, row in a["requesters"].items() if row["native_master"]}
    require(USB in enabled and current["masters_after_usb_fence"] == sorted(enabled - {USB}),
            "unmatched terminal change")
    cap = int(raw["CAP"], 16)
    return dict(releases=[first["release"], last["release"]], paired_functions=len(a["requesters"]),
                active_before=len(enabled), active_after=len(current["masters_after_usb_fence"]),
                bus_master_disabled=[USB], read_drain_supported=bool(cap & (1 << 55)),
                write_drain_supported=bool(cap & (1 << 54)),
                last_read_to_first_fence_us=[t["last_remapper_read_to_first_fence_check_us"]
                                             for t in (prior, current)],
                queued_invalidation_enabled_at_samples=False, drain_completion_observed=False,
                continuous_isolation_proven=False, memory_reuse_authorized=False,
                native_takeover_authorized=False)


def verify(stop, dma, payloads, stop_screen, dma_screen):
    return compare(review(stop, payloads, stop_screen), review(dma, payloads, dma_screen))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stop", type=Path)
    parser.add_argument("dma", type=Path)
    for name in ("payloads", "stop-screen", "dma-screen"):
        parser.add_argument("--"+name, type=Path, required=True)
    print(json.dumps(verify(**vars(parser.parse_args())), indent=2))
