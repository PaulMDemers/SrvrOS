"""Verify the BCM4360 include-all remapper rehearsal. No DMA authority."""
import json
import sys
from pathlib import Path

import pro112_ecam
import pro112_alias
import pro112_aer
import pro112_wlan
from hardware_air61_read_qualification import bind_source, qualification_envelope
from pro112_binding import CACHE_DONE, cache_proof, firmware, require

DONE = "pro112-peer: unit=1 attempted=1 retired=1 reads=0 writes=0 attach=0"


def verify(folder):
    boot, final = [(folder / name).read_text() for name in ("boot.log", "exit.log")]
    boundaries = pro112_aer.compare(boot, final)
    baseline = pro112_wlan.verify(boot, final)
    require([line for line in boot.splitlines() if line.startswith("pro112-peer:")] == [DONE]
            and boot.index(pro112_alias.DONE) < boot.index(DONE), "missing or refused rehearsal")
    early = pro112_ecam.verified_receipt(folder, peer=True)
    alias = pro112_alias.census(boot)
    require(early["root"] == alias["root"], "changed ECAM root")
    cache = cache_proof(boot)
    hits = pro112_alias.inspect_graph(alias, cache["cpu_samples"][0])["drhd_aliases"]
    require(not hits["0xfed90000"] and not hits["0xfed91000"], "prior DRHD alias")
    proof = qualification_envelope((folder/"window.log").read_text(), final, folder.name,
                                   pro112=True, peer=True)
    require("passes" in proof and proof["root"] == alias["root"], "window or root")
    result = bind_source(proof, alias, cache, firmware(boot, completion=CACHE_DONE), folder.name)
    result["passes"] = [{k:v[k] for k in ("begin", "end", "pages", "words", "target_reads",
                                           "retirement_verified", "claim_released")}
                        for v in result["passes"]]
    return dict(boundaries=boundaries, baseline=baseline, rehearsal=result,
                unit="0xfed91000", dma_isolation="unverified", attach=False)


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
