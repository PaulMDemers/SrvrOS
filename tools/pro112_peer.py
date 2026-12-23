"""Verify the BCM4360 include-all remapper rehearsal. No DMA authority."""
import json
import argparse
from pathlib import Path

import hardware_air61_register_sample as sampler
from haswell_vtd_capability_audit import decode_sample
import pro112_ecam
import pro112_alias
import pro112_aer
import pro112_wlan
from hardware_air61_read_qualification import bind_source, qualification_envelope
from pro112_binding import CACHE_DONE, cache_proof, firmware, require

DONE = "pro112-peer: unit=1 attempted=1 retired=1 reads=0 writes=0 attach=0"


SAMPLED = "pro112-peer: unit=1 attempted=1 retired=1 sample=1 writes=0 attach=0"


def translation(rows):
    status = decode_sample(rows)
    raw = status["raw"]
    # Linux dmar1 on this exact machine. Do not accept the graphics unit.
    require(int(raw["CAP"], 16) == 0xd2008020660462 and int(raw["ECAP"], 16) == 0xf010da,
            "include-all capabilities differ from Ubuntu")
    enabled = status["sampled_status"]["translation_enabled"]
    return status, ("requester_context_unverified" if enabled else "translation_disabled_at_samples")


def verify(folder, *, sample=False):
    boot, final = [(folder / name).read_text() for name in ("boot.log", "exit.log")]
    boundaries = pro112_aer.compare(boot, final)
    baseline = pro112_wlan.verify(boot, final)
    done = SAMPLED if sample else DONE
    for log in (boot, final):
        require([line for line in log.splitlines() if line.startswith("pro112-peer:")] == [done]
                and log.index(pro112_alias.DONE) < log.index(done), "missing or refused peer check")
    early = pro112_ecam.verified_receipt(folder, peer=True)
    alias = pro112_alias.census(boot)
    require(early["root"] == alias["root"], "changed ECAM root")
    cache = cache_proof(boot)
    hits = pro112_alias.inspect_graph(alias, cache["cpu_samples"][0])["drhd_aliases"]
    require(not hits["0xfed90000"] and not hits["0xfed91000"], "prior DRHD alias")
    envelope = sampler.envelope if sample else qualification_envelope
    proof = envelope((folder/"window.log").read_text(), final, folder.name, pro112=True, peer=True)
    require("passes" in proof and proof["root"] == alias["root"], "window or root")
    result = bind_source(proof, alias, cache, firmware(boot, completion=CACHE_DONE), folder.name)
    isolation = "unverified"
    if sample:
        result = sampler.sampled(result)
        result["include_all"], isolation = translation(result["raw_samples"][0])
    fields = ("begin", "end", "pages", "words", "target_reads", "retirement_verified", "claim_released")
    if sample:
        fields += ("slot_begin", "slot_end")
    result["passes"] = [{k: v[k] for k in fields} for v in result["passes"]]
    key = "sample" if sample else "rehearsal"
    return dict(boundaries=boundaries, baseline=baseline, unit="0xfed91000",
                dma_isolation=isolation, attach=False, **{key: result})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--sample", action="store_true")
    args = parser.parse_args()
    print(json.dumps(verify(args.folder, sample=args.sample), indent=2))
