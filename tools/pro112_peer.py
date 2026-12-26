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


STATE = "pro112-vtdstate: unit=1 passes=2 slots=27 writes=0 fence=0 attach=0"


def translation(rows):
    status = decode_sample(rows)
    raw = status["raw"]
    # Linux dmar1 on this exact machine. Do not accept the graphics unit.
    require(int(raw["CAP"], 16) == 0xd2008020660462 and int(raw["ECAP"], 16) == 0xf010da,
            "include-all capabilities differ from Ubuntu")
    enabled = status["sampled_status"]["translation_enabled"]
    return status, ("requester_context_unverified" if enabled else "translation_disabled_at_samples")


def verify(folder, *, sample=False, vtd_state=False, census=False, peerhold=False, usbplan=False,
           usbspan=False, irqquiet=False, usbevents=False, usbidle=False, usbowner=False, usbstop=False, usbdma=False,
           draincheck=False, fwmap=False, eficlients=False, rejected_clients=False):
    require(not rejected_clients or (fwmap and not eficlients), "conflicting EFI profiles")
    require(not eficlients or fwmap, "EFI clients require the firmware map")
    require(not fwmap or draincheck, "firmware inventory requires register observations")
    require(not draincheck or usbdma, "drain inventory requires the fenced logger")
    require(not usbdma or usbstop, "DMA fence requires terminal USB stop")
    require(not usbstop or usbowner, "USB stop requires controller readback")
    require(not usbowner or usbidle, "controller readback requires USB idle interval")
    require(not usbidle or usbevents, "USB idle interval requires event accounting")
    require(not usbevents or irqquiet, "USB events require interrupt checkpoints")
    require(not irqquiet or usbspan, "interrupt checkpoints require USB submissions")
    require(not usbspan or usbplan, "USB submission check requires a USB plan")
    require(not usbplan or peerhold, "USB plan requires peer hold")
    require(not peerhold or (sample and not vtd_state and not census), "wrong peer hold profile")
    require(not census or vtd_state, "census requires extended register state")
    require(not vtd_state or sample, "extended state requires a sample")
    boot, final = [(folder / name).read_text() for name in ("boot.log", "exit.log")]
    from pro112_smc_timer import MARKER, native_receipt
    from pro112_usb_plan import LINK
    if LINK in boot or LINK in final:
        require(MARKER in boot and MARKER in final, "unexpected link profile")
    if MARKER in boot or MARKER in final:
        require(eficlients or rejected_clients, "unexpected timer profile")
    if rejected_clients:
        from pro112_eficlients import refusal
        failure = refusal(boot, final)
    else:
        for log in (boot, final):
            require(eficlients or "pro112-logdisk:" not in log, "unexpected direct workspace")
            require("pro112-efifault:" not in log and "pro112-efigroup:" not in log and
                    (eficlients or not any(k in log for k in ("pro112-efilinks:", "pro112-efichild:", "pro112-efistage:", "pro112-efiorigin:",
                                                              "pro112-efitree:", "pro112-efiedge:", "pro112-efirefs:", "pro112-efiref:"))) and
                    ("pro112-eficlients:" in log) == eficlients and
                    (not fwmap or ("pro112-efipci:" in log) == eficlients), "wrong EFI client profile")
    require(("pro112-fwmap:" in boot) == fwmap == ("pro112-fwmap:" in final),
            "wrong firmware inventory profile")
    require(("pro112-draincheck:" in boot) == draincheck == ("pro112-draincheck:" in final),
            "wrong register inventory profile")
    require("pro112-usbdma:" not in boot and ("pro112-usbdma:" in final) == usbdma,
            "unexpected USB DMA profile")
    require(usbstop or ("pro112-usbpf:" not in boot and "pro112-usbpf:" not in final),
            "unexpected USB pager observation")
    require("pro112-usbstop:" not in boot and ("pro112-usbstop:" in final) == usbstop,
            "unexpected USB shutdown profile")
    boundaries = pro112_aer.compare(boot, final)
    baseline = pro112_wlan.verify(boot, final)
    if usbspan:
        from pro112_usb_span import check_initial_extent
        check_initial_extent(boot, final)
    done = SAMPLED if sample else DONE
    for log in (boot, final):
        require(("pro112-usbowner:" in log) == usbowner and "pro112-usbowner: refused" not in log,
                "unexpected or refused USB controller check")
        # Report a late worker startup before its downstream USB plan refusal.
        require(not usbidle or "usb-hotplug:" not in log, "unexpected hotplug during USB idle trial")
        require(usbidle or "pro112-logger:" not in log, "unexpected USB logger profile")
        require(("pro112-usbidle:" in log) == usbidle, "unexpected USB idle profile")
        require(("pro112-usbevents:" in log) == usbevents, "unexpected USB event profile")
        require(("pro112-irqquiet:" in log) == irqquiet and ("pro112-serial:" in log) == irqquiet,
                "unexpected interrupt profile")
        require(("pro112-usbspan:" in log) == usbspan, "unexpected USB submission profile")
        require(("pro112-usbplan:" in log) == usbplan, "unexpected USB plan profile")
        require(("pro112-census:" in log) == (census or peerhold) and
                ("pro112-peerhold:" in log) == peerhold, "unexpected PCI census profile")
        require([line for line in log.splitlines() if line.startswith("pro112-vtdstate:")] ==
                ([STATE] if vtd_state else []), "unexpected register inventory")
        require([line for line in log.splitlines() if line.startswith("pro112-peer:")] == [done]
                and log.index(pro112_alias.DONE) < log.index(done), "missing or refused peer check")
        if vtd_state:
            require(log.index(STATE) < log.index(pro112_alias.DONE) and
                    not any(line.startswith(("pro112-fence:", "pro112-fence-end:", "pro112-route:",
                                             "pro112-barmap:", "pro112-selector:")) for line in log.splitlines()),
                    "mixed diagnostic or late register inventory")
    early = pro112_ecam.verified_receipt(folder, peer=True)
    alias = pro112_alias.census(boot)
    require(early["root"] == alias["root"], "changed ECAM root")
    cache = cache_proof(boot)
    hits = pro112_alias.inspect_graph(alias, cache["cpu_samples"][0])["drhd_aliases"]
    require(not hits["0xfed90000"] and not hits["0xfed91000"], "prior DRHD alias")
    envelope = sampler.envelope if sample else qualification_envelope
    opts = {"vtd_state": True} if vtd_state else {}
    proof = envelope((folder/"window.log").read_text(), final, folder.name, pro112=True, peer=True, **opts)
    require("passes" in proof and proof["root"] == alias["root"], "window or root")
    source = firmware(boot, completion=CACHE_DONE)
    result = bind_source(proof, alias, cache, source, folder.name)
    isolation = "unverified"
    if sample:
        result = sampler.sampled(result, **opts)
        rows = result["raw_samples"][0]
        if vtd_state:
            from pro112_vtd_state import decode, table_layout
            result["inherited_registers"] = decode(rows)
            result["table_layout"] = table_layout(rows, source["samples"][0]["catalog"])
            rows = rows[:12]
        result["include_all"], isolation = translation(rows)
    fields = ("begin", "end", "pages", "words", "target_reads", "retirement_verified", "claim_released")
    if sample:
        fields += ("slot_begin", "slot_end")
    result["passes"] = [{k: v[k] for k in fields} for v in result["passes"]]
    key = "sample" if sample else "rehearsal"
    report = dict(boundaries=boundaries, baseline=baseline, unit="0xfed91000",
                  dma_isolation=isolation, attach=False, **{key: result})
    if census:
        from pro112_census import decode
        report["census"] = decode(boot, final, result["passes"], baseline)
    if peerhold:
        from pro112_peer_hold import check
        check(boot, final, report, irqquiet=irqquiet)
    if usbplan:
        from pro112_usb_plan import receipts
        report["usb_plan"] = receipts(boot, final)
    if usbspan:
        from pro112_usb_span import submissions
        report["usb_submissions"] = submissions(boot, final, report["usb_plan"])
    if irqquiet:
        from pro112_irq_quiet import receipts as irq_receipts
        report["interrupts"] = irq_receipts(boot, final)
    if usbevents:
        from pro112_usb_events import receipts as event_receipts
        report["usb_events"] = event_receipts(boot, final, report["usb_submissions"])
    if usbidle:
        from pro112_usb_idle import receipts as idle_receipts
        report["usb_idle"] = idle_receipts(boot, final, report)
    if usbowner:
        from pro112_usb_owner import receipts as owner_receipts
        report["usb_owner"] = owner_receipts(boot, final, report)
    if usbstop:
        from pro112_usb_stop import plan
        report["usb_stop"] = plan(boot, final, report)
    if usbdma:
        from pro112_usb_dma import plan as dma_plan
        report["usb_dma"] = dma_plan(boot, final, report)
    if draincheck:
        from pro112_drain_check import receipts as drain_receipts
        report["drain_check"] = drain_receipts(boot, final, report)
    if fwmap:
        from pro112_fwmap import receipts as firmware_receipts
        report["firmware_map"] = firmware_receipts(boot, final, report)
        if MARKER in boot or MARKER in final:
            report["smc_timer"] = native_receipt(boot, final, report)
            if "link" in report["usb_plan"]:
                times = [s["us"] for s in report["usb_plan"]["link"]["samples"]]
                owner = report["usb_owner"]["samples"]
                require(report["firmware_map"]["samples"][2]["us"] <= times[0] <= times[1]
                        <= owner[0]["us"] <= owner[1]["us"] <= times[2] <= times[3] <= times[4]
                        <= owner[2]["us"], "link outside controller checkpoints")
    if rejected_clients:
        report["efi_refusal"] = failure
    if eficlients:
        from pro112_eficlients import receipts as client_receipts
        report["efi_clients"] = client_receipts(boot, final, report)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--sample", action="store_true")
    args = parser.parse_args()
    print(json.dumps(verify(args.folder, sample=args.sample), indent=2))
