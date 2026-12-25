"""Synthetic pre-Limine records. A quiet inventory never authorizes a transfer."""
from pathlib import Path
import json
import tempfile
import unittest
from unittest.mock import patch

import pro112_eficlients as clients
from pro112_efipci import FIELDS

RELEASE = "0123456789abcdef"
OBS = dict(boundaries={
    "00:1c.2": dict(before=dict(device="0x11000e", link="0x70110043")),
    "02:00.0": dict(before=dict(command="0x8100006", device="0x123c10", link="0x10110143",
                               header="0x13c10001", ue="0x8000", ce="0x2000"))})


def log(native=True, *, legacy=False):
    values = [0x11000e, 0x70110043, 0x08100006, 0x123c10, 0x10110143, 0x11000e, 0x13c10001, 0x8000, 0x2000]
    header = f"pro112-eficlients: release=0x{RELEASE} checked=21 closed=21 iommu=0 watchdog=1"
    lines = [header+("" if legacy else " links=1")+" authority=none"]
    for rid, present, modes in [(512, native, 0), (226, native, 8), (251, False, 0), (160, True, 48),
                                (1024, True, 16), (228, True, 2)]:
        flags = modes if present else 0
        lines.append(f"pro112-eficlients: rid={rid} present={int(present)} entries={int(bool(flags))} "
                     f"opens={int(bool(flags))} modes={flags}")
    if not legacy:
        lines.append("pro112-efilinks: drivers=0 children=0 linked=0 pci_children=0 shared=0 targets=0")
    lines.append(f"pro112-efipci: release=0x{RELEASE} valid={int(native)}"+
                 "".join(f" {k}=0x{v if native else 0:016x}" for k, v in zip(FIELDS, values))+
                 f" extended={int(native)}")
    if native:
        lines.append("pro112-fwmap: phase=0 cpu=0 smi=13 us=10000")
    return "\n".join(lines)


def child_log(native=True):
    s = log(native).replace("links=1 authority", "links=1 child=1 authority")
    if native:
        s = s.replace("entries=0 opens=0 modes=0", "entries=4 opens=23 modes=27", 1).replace(
            "drivers=0 children=0 linked=0", "drivers=1 children=1 linked=1")
        row = "protocols=3 known=3 entries=3 opens=5 modes=18 managing=2 other=1 targets=9"
    else:
        row = "protocols=0 known=0 entries=0 opens=0 modes=0 managing=0 other=0 targets=0"
    return s.replace("pro112-efipci:", clients.CHILD+" "+row+"\npro112-efipci:")


def trace_log(native=True):
    counts = "listed=3 classes=3" if native else "listed=0 classes=0"
    row = f"{clients.TRACE} complete=1 {counts} opened=21 closed=21"
    return child_log(native).replace("child=1 authority", "child=1 trace=1 authority").replace(
        "pro112-efipci:", row+"\npro112-efipci:")


def origin_log(native=True):
    text = trace_log(native).replace("trace=1 authority", "trace=1 origin=1 authority")
    if native:
        text = text.replace("entries=3 opens=5 modes=18", "entries=4 opens=6 modes=18")
        counts = "interfaces=2 matched=1 path_entries=1 network_entries=2 path_opens=2 network_opens=1"
    else:
        counts = "interfaces=1 matched=0 path_entries=0 network_entries=0 path_opens=0 network_opens=0"
    return text.replace("pro112-efipci:", f"{clients.ORIGIN} {counts}\npro112-efipci:")


def tree_log(native=True):
    text = origin_log(native).replace("origin=1 authority", "origin=1 tree=1 authority")
    tree = f"{clients.TREE} nodes=0 agents=0 edges=0 protocols=0 entries=0 classes=0\n"
    if native:
        text = text.replace("modes=18 managing=2", "modes=26 managing=2")
        tree = (f"{clients.TREE} nodes=2 agents=2 edges=3 protocols=4 entries=5 classes=7\n"
                f"{clients.EDGE} source=1 slot=1 class=2 mode=16 agent=1 parent=1 child=0 targets=1 peers=1 opens=1\n"
                f"{clients.EDGE} source=1 slot=2 class=1 mode=8 agent=2 parent=0 child=2 targets=8 peers=2 opens=2\n"
                f"{clients.EDGE} source=2 slot=1 class=4 mode=16 agent=2 parent=0 child=0 targets=8 peers=2 opens=1\n")
    return text.replace("pro112-efipci:", tree+"pro112-efipci:")


def refs_log(native=True):
    text = tree_log(native).replace("tree=1 authority", "tree=1 refs=1 authority")
    rows = f"{clients.REFS} entries=0 additional_agents=0\n"
    if native:
        text = (text.replace("entries=4 opens=6 modes=26", "entries=7 opens=10 modes=31")
                .replace("path_entries=1 network_entries=2", "path_entries=2 network_entries=5")
                .replace("protocols=4 entries=5", "protocols=4 entries=8"))
        rows = (f"{clients.REFS} entries=3 additional_agents=1\n"
                f"{clients.REF} index=1 mode=1 agent=2 node=0 controller=255 parent=0 targets=8 peers=2 path=1 opens=1\n"
                f"{clients.REF} index=2 mode=2 agent=3 node=2 controller=1 parent=0 targets=0 peers=0 path=0 opens=2\n"
                f"{clients.REF} index=3 mode=4 agent=0 node=0 controller=0 parent=0 targets=0 peers=0 path=0 opens=1\n")
    return text.replace("pro112-efipci:", rows+"pro112-efipci:")


class References(unittest.TestCase):
    def test_modes_aliases_and_vm(self):
        text = refs_log()
        report = clients.receipts(text, text, OBS)["references"]
        self.assertFalse(report["disconnect_authorized"] or report["close_authorized"])
        known, new, anonymous = report["entries"]
        self.assertEqual(known["shared_targets"], [clients.USB])
        self.assertTrue(known["management_agent"] and known["device_path_agent"])
        self.assertEqual(known["controller"], "outside_tree")
        self.assertEqual((new["mode"], new["opens"], new["agent_node"]), ("get_protocol", 2, 2))
        self.assertFalse(new["management_agent"])
        self.assertIsNone(anonymous["agent"])
        self.assertEqual(clients.vm(refs_log(False), RELEASE)["references"]["entries"], [])
        self.assertNotIn("references", clients.vm(tree_log(False), RELEASE))

    def test_malformed_drift_and_truncation(self):
        text = refs_log()
        for old, new in ((" refs=1", ""), ("entries=3 additional", "entries=2 additional"),
                         ("additional_agents=1", "additional_agents=2"), ("network_entries=5", "network_entries=4"),
                         ("index=1 mode=1", "index=2 mode=1"), ("index=2 mode=2", "index=2 mode=8"),
                         ("agent=3 node=2", "agent=4 node=2"), ("node=2 controller=1", "node=3 controller=1"),
                         ("controller=255", "controller=3"), ("peers=2 path=1", "peers=1 path=1"),
                         ("peers=2 path=1", "peers=2 path=0"), ("path=0 opens=2", "path=0 opens=3"),
                         ("agent=0 node=0", "agent=0 node=1"), ("agent=3 node=2", "agent=2 node=2")):
            bad = text.replace(old, new)
            self.assertNotEqual(bad, text)
            with self.subTest(change=new), self.assertRaises(ValueError):
                clients.receipts(bad, bad, OBS)
        for line in text.splitlines(True):
            if line.startswith((clients.REF, clients.REFS)):
                with self.assertRaises(ValueError):
                    clients.receipts(text.replace(line, ""), text.replace(line, ""), OBS)
        with self.assertRaises(ValueError):
            clients.receipts(text, text.replace("controller=255", "controller=0"), OBS)


class Clients(unittest.TestCase):
    def test_management_graph_and_vm_boundary(self):
        text = tree_log()
        tree = clients.receipts(text, text, OBS)["tree"]
        self.assertEqual(tree["agents"], 2)
        self.assertEqual(tree["nodes"], 2)
        self.assertEqual(tree["edges"][1]["other_pci_functions"], 1)
        self.assertEqual(tree["edges"][2]["shared_targets"], [clients.USB])
        self.assertEqual(tree["edges"][2]["protocol_class"], "ManagedNetwork")
        self.assertFalse(tree["disconnect_authorized"])
        vm = tree_log(False)
        self.assertEqual(clients.vm(vm, RELEASE)["tree"]["nodes"], 0)
        with self.assertRaises(ValueError):
            clients.vm(vm.replace("edges=0", "edges=1"), RELEASE)

    def test_invalid_or_incomplete_management_graph(self):
        text = tree_log()
        for src, dst in [(" tree=1", ""), ("nodes=2", "nodes=3"), ("edges=3", "edges=2"),
                         ("agents=2", "agents=3"), ("source=2", "source=3"), ("agent=2", "agent=3"),
                         ("parent=1", "parent=0"), ("child=2", "child=1"), ("child=2", "child=0"),
                         ("slot=2", "slot=1"), ("slot=2", "slot=4"), ("class=4", "class=3"),
                         ("entries=5", "entries=4"), ("peers=2", "peers=0"), ("mode=8", "mode=2"),
                         ("targets=8 peers=2 opens=1", "targets=16 peers=2 opens=1"),
                         ("peers=2 opens=2", "peers=2 opens=6"), ("opens=1\npro112-efipci:", "opens=0\npro112-efipci:")]:
            altered = text.replace(src, dst)
            self.assertNotEqual(text, altered)
            with self.subTest(dst=dst), self.assertRaises(ValueError):
                clients.receipts(altered, altered, OBS)
        with self.assertRaises(ValueError):
            clients.receipts(text, text.replace("peers=2", "peers=3"), OBS)

    def test_descendant_failure_is_never_an_empty_tree(self):
        log = ("pro112-efipci: rejected=9\n"
               "pro112-efifault: stage=16 reason=4 status=14 index=2 listed=18 classes=11 opened=25 closed=24\n"
               "pro112-fwmap: phase=0 cpu=0 smi=13 us=50703\npro112-logdisk: port=5 slot=1 ready=1")
        self.assertEqual(clients.refusal(log, log)["stage"], "capture dependencies")
        for bad in (log.replace("index=2", "index=1"), log.replace("index=2", "index=33"),
                    log.replace("stage=16", "stage=17")):
            with self.assertRaises(ValueError):
                clients.refusal(bad, bad)

    def test_preexisting_references_are_counted_and_remain_outstanding(self):
        s = origin_log()
        report = clients.receipts(s, s, OBS)
        self.assertEqual(report["child"]["opens"], 6)
        self.assertEqual(report["origin"]["path_image_opens"], 2)
        self.assertEqual(report["origin"]["network_image_opens"], 1)
        for key in ("creator_proven", "close_authorized", "disconnect_authorized"):
            self.assertFalse(report["origin"][key])
        self.assertFalse(clients.vm(origin_log(False), RELEASE)["origin"]["matched"])
        for src, dst in [(" origin=1", ""), ("interfaces=2", "interfaces=17"),
                         ("matched=1", "matched=0"), ("path_entries=1", "path_entries=0"),
                         ("path_entries=1", "path_entries=3"), ("path_opens=2", "path_opens=0"),
                         ("network_opens=1", "network_opens=5"), ("interfaces=2", "interfaces=0"),
                         ("modes=18 managing", "modes=17 managing"), ("entries=4 opens=6", "entries=3 opens=6")]:
            altered = s.replace(src, dst)
            with self.subTest(dst=dst), self.assertRaises(ValueError):
                clients.receipts(altered, altered, OBS)
        with self.assertRaises(ValueError):
            clients.receipts(s, s.replace("interfaces=2", "interfaces=1"), OBS)

    def test_preopen_failures_do_not_supply_client_reports(self):
        log = ("pro112-efipci: rejected=9\n"
               "pro112-efifault: stage=15 reason=25 status=0 index=2 listed=18 classes=11 opened=25 closed=25\n"
               "pro112-fwmap: phase=0 cpu=0 smi=13 us=50703\npro112-logdisk: port=5 slot=1 ready=1")
        self.assertEqual(clients.refusal(log, log)["reason"], "pre-open client drift")
        early = log.replace("15 reason=25 status=0 index=2 listed=18 classes=11 opened=25 closed=25",
                            "14 reason=4 status=14 index=1 listed=0 classes=0 opened=0 closed=0")
        self.assertEqual(clients.refusal(early, early)["stage"], "pre-open networks")
        for bad in (early.replace("index=1", "index=0"), early.replace("index=1", "index=33"),
                    log.replace("index=2", "index=0"), log.replace("reason=25", "reason=6"),
                    log.replace("stage=15", "stage=13")):
            with self.assertRaises(ValueError):
                clients.refusal(bad, bad)

    def test_completion_trace(self):
        s = trace_log()
        self.assertTrue(clients.receipts(s, s, OBS)["trace_complete"])
        self.assertTrue(clients.vm(trace_log(False), RELEASE)["trace_complete"])
        for src, dst in [(" trace=1", ""), ("listed=3", "listed=4"), ("classes=3", "classes=5"),
                         ("opened=21", "opened=22"), ("complete=1", "complete=0"),
                         (clients.TRACE, clients.TRACE+"\n"+clients.TRACE)]:
            altered = s.replace(src, dst)
            with self.subTest(dst=dst), self.assertRaises(ValueError):
                clients.receipts(altered, altered, OBS)

    def test_refused_groups_require_all_rows_and_never_enter_inventory(self):
        head = ("pro112-efipci: rejected=9\n"
                "pro112-efifault: stage=13 reason=23 status=0 index=0 listed=18 classes=11 opened=25 closed=25\n")
        tail = "pro112-fwmap: phase=0 cpu=0 smi=13 us=50703\npro112-logdisk: port=5 slot=1 ready=1"
        rows = [f"{clients.GROUP} flags={i} entries=1 first=1 classes=2 unknown=0 modes=16 "
                f"anonymous=0 managing=1 parent={int(i == 1)} targets={target}\n"
                for i, target in enumerate((8, 1, 0, 0))]
        log = head+"".join(rows)+tail
        result = clients.refusal(log, log)
        groups = result["child_groups"]
        self.assertFalse(result["inventory_verified"] or result["native_takeover_authorized"])
        self.assertEqual(groups[0]["shared_targets"], [clients.USB])
        self.assertEqual(groups[1]["shared_targets"], [clients.CARD])
        self.assertTrue(groups[2]["observer_agent"] and not groups[2]["zero_opens"])
        self.assertTrue(groups[3]["observer_agent"] and groups[3]["zero_opens"])
        with self.assertRaises(ValueError):
            clients.refusal(log, log.replace("targets=8", "targets=16"))
        for src, dst in [(rows[1], ""), (rows[2], rows[1]), ("reason=23", "reason=6"),
                         ("stage=13", "stage=12"), ("first=1", "first=19"), ("entries=1", "entries=65"),
                         ("classes=2", "classes=4"), ("unknown=0", "unknown=1"),
                         ("managing=1", "managing=0"), ("targets=0", "targets=1"),
                         ("targets=1", "targets=0"), ("anonymous=0", "anonymous=1"),
                         ("modes=16", "modes=2"), ("closed=25", "closed=24")]:
            bad = log.replace(src, dst)
            with self.subTest(dst=dst), self.assertRaises(ValueError):
                clients.refusal(bad, bad)
        with self.assertRaises(ValueError):
            clients.extract(trace_log()+rows[0])

    def test_rejected_child_query_cannot_verify_inventory(self):
        early = "pro112-efipci: rejected=9\n"
        late = "pro112-fwmap: phase=0 cpu=0 smi=13 us=50703\npro112-logdisk: port=5 slot=1 ready=1"
        row = "pro112-efifault: stage=6 reason=4 status=14 index=1 listed=2 classes=3 opened=25 closed=25\n"
        old, new = early+late, early+row+late
        self.assertNotIn("stage", clients.refusal(old, old))
        detail = clients.refusal(new, new)
        self.assertEqual(detail["observed_classes"], ["DevicePath", "SimpleNetwork"])
        self.assertEqual(detail["stage"], "child clients before")
        self.assertFalse(detail["inventory_verified"] or detail["disconnect_authorized"])
        with self.assertRaises(ValueError):
            clients.refusal(old, new)
        with self.assertRaises(ValueError):
            clients.receipts(new, new, OBS)
        for src, dst in [("stage=6", "stage=0"), ("stage=6", "stage=11"), ("index=1", "index=3"),
                         ("status=14", "status=0"), ("reason=4", "reason=255"), ("closed=25", "closed=26"),
                         ("listed=2", "listed=1"), ("classes=3", "classes=256"), (row, row+row),
                         (row, "pro112-efilinks: drivers=0\n"), (row, "gap\n"+row)]:
            bad = new.replace(src, dst)
            with self.subTest(dst=dst), self.assertRaises(ValueError):
                clients.refusal(bad, bad)


    def test_child_and_recovery_agents(self):
        s = child_log()
        child = clients.receipts(s, s, OBS)["child"]
        self.assertEqual(child["classes"], ["DevicePath", "SimpleNetwork"])
        self.assertEqual(child["unclassified"], 1)
        self.assertEqual(child["shared_targets"], [clients.CARD, clients.USB])
        self.assertFalse(child["disconnect_authorized"])
        empty = s.replace("entries=3 opens=5 modes=18 managing=2 other=1 targets=9",
                          "entries=0 opens=0 modes=0 managing=0 other=0 targets=0")
        self.assertEqual(clients.receipts(empty, empty, OBS)["child"]["entries"], 0)
        for src, dst in [(" child=1", ""), ("protocols=3", "protocols=1"), ("protocols=3", "protocols=65"),
                         ("known=3", "known=256"), ("entries=3", "entries=257"), ("opens=5", "opens=2"),
                         ("modes=18", "modes=16"), ("managing=2", "managing=0"), ("other=1", "other=3"),
                         ("targets=9", "targets=8"), ("targets=9", "targets=5"), ("other=1", "other=0"),
                         ("linked=1", "linked=0"), ("pci_children=0", "pci_children=1"),
                         (clients.CHILD, clients.CHILD+"\n"+clients.CHILD)]:
            changed = s.replace(src, dst)
            with self.subTest(dst=dst), self.assertRaises(ValueError):
                clients.receipts(changed, changed, OBS)
        with self.assertRaises(ValueError):
            clients.receipts(s, s.replace("known=3", "known=5"), OBS)
        vm = child_log(False)
        self.assertEqual(clients.vm(vm, RELEASE)["child"]["protocols"], 0)
        with self.assertRaises(ValueError):
            clients.vm(vm.replace("protocols=0", "protocols=1"), RELEASE)


    def test_firmware_boundaries(self):
        rec = clients.receipts(log(), log(), OBS)
        rows = rec["devices"]
        self.assertEqual(rec["missing_handles"], [clients.SMBUS])
        self.assertTrue(rows[clients.PORT]["child"])
        self.assertTrue(rows[clients.USB]["driver"] and rows[clients.USB]["exclusive"])
        self.assertEqual(rows[clients.CARD]["opens"], 0)
        self.assertEqual(rec["watchdog_handles"], 1)
        for key in ("native_takeover_authorized", "firmware_release_proven", "continuous_dma_proven",
                    "continuous_irq_proven", "independent_recovery_proven"):
            self.assertIs(rec[key], False)

    def test_missing_or_inconsistent(self):
        for old, new in [("closed=21", "closed=20"), ("checked=21", "checked=129"),
                         ("iommu=0", "iommu=129"), ("watchdog=1", "watchdog=200"),
                         ("rid=226", "rid=512"), ("rid=512 present=1", "rid=512 present=0"),
                         ("modes=8", "modes=64"), ("modes=8", "modes=24"),
                         ("entries=0 opens=0", "entries=0 opens=1"), ("opens=1", "opens=4294967296"),
                         ("opens=1", "opens=0"), ("08100006", "08100402"),
                         ("extended=1", "extended=0"), ("phase=0", "phase=1"),
                         ("authority=none", "authority=granted"), ("rid=160", "rid=160\nnoise"),
                         ("pro112-efipci: release=0x0", "pro112-efipci: release=0x1")]:
            bad = log().replace(old, new)
            with self.subTest(old=old, new=new), self.assertRaises(ValueError):
                clients.receipts(bad, bad, OBS)
        with self.assertRaises(ValueError):
            clients.receipts(log(), log().replace("iommu=0", "iommu=1"), OBS)

    def test_relationships_and_shared_recovery_controllers(self):
        example = log().replace("entries=0 opens=0 modes=0", "entries=4 opens=23 modes=27", 1).replace(
            "drivers=0 children=0 linked=0 pci_children=0 shared=0 targets=0",
            "drivers=1 children=1 linked=1 pci_children=0 shared=3 targets=24")
        result = clients.receipts(example, example, OBS)["relationships"]
        self.assertEqual(result["shared_targets"], [clients.USB, clients.SATA])
        self.assertEqual(result["other_shared_functions"], 1)
        self.assertEqual(result["children_with_driver_agent"], 1)
        self.assertFalse(result["disconnect_authorized"])
        for old, new in [("drivers=1", "drivers=2"), ("drivers=1", "drivers=0"),
                         ("children=1", "children=0"), ("linked=1", "linked=2"),
                         ("pci_children=0", "pci_children=2"), ("shared=3", "shared=1"),
                         ("shared=3", "shared=19"), ("targets=24", "targets=1"),
                         ("targets=24", "targets=4"), ("targets=24", "targets=64"),
                         ("pro112-efilinks:", "pro112-efilinks:\npro112-efilinks:")]:
            bad = example.replace(old, new)
            with self.subTest(new=new), self.assertRaises(ValueError):
                clients.receipts(bad, bad, OBS)
        with self.assertRaises(ValueError):
            clients.receipts(example, example.replace("linked=1", "linked=0"), OBS)
        with self.assertRaises(ValueError):
            clients.vm(log(False).replace("shared=0", "shared=1"), RELEASE)

    def test_prior_archive_stays_distinct(self):
        legacy = log(legacy=True)
        self.assertNotIn("relationships", clients.receipts(legacy, legacy, OBS))
        with self.assertRaises(ValueError):
            clients.receipts(legacy, log(), OBS)
        for bad in (log().replace(" links=1", ""), legacy.replace(" authority", " links=1 authority")):
            with self.assertRaisesRegex(ValueError, "unexpected EFI links"):
                clients.receipts(bad, bad, OBS)
        clients.vm(log(False, legacy=True), RELEASE, legacy=True)
        with self.assertRaises(ValueError):
            clients.vm(log(False, legacy=True), RELEASE)
        with self.assertRaises(ValueError):
            clients.vm(log(False), RELEASE, legacy=True)

    def test_vm_never_matches_card(self):
        self.assertEqual(clients.vm(log(False), RELEASE)["checked"], 21)
        for bad in [log(), log(False)+clients.DISK, log(False)+"\npro112-fence: writes=1", log(False).replace("closed=21", "closed=20")]:
            with self.assertRaises(ValueError):
                clients.vm(bad, RELEASE)

    def test_release_and_helper_required(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(clients, "inventory_return") as audit:
            d = Path(tmp)
            run = d / "run.json"
            run.write_text(json.dumps(dict(release=RELEASE, expected_receipts=clients.MARKERS)))
            (d / RELEASE).mkdir()
            manifest = d / RELEASE / "manifest.json"
            manifest.write_text('{"sha256":{}}')
            record = dict(observation=dict(efi_clients=dict(release=RELEASE)))
            audit.return_value = record
            with self.assertRaisesRegex(ValueError, "agent profile"):
                clients.verify_return(d, d)
            record["observation"]["efi_clients"]["relationships"] = {}
            with self.assertRaisesRegex(ValueError, "missing EFI"):
                clients.verify_return(d, d)
            manifest.write_text('{"sha256":{"loader/P112PCI.EFI":"digest"}}')
            self.assertEqual(clients.verify_return(d, d), record)
            audit.assert_called_with(d, d, clients.MARKERS, clients.session)
            run.write_text(json.dumps(dict(release=RELEASE, expected_receipts=clients.DISK_MARKERS)))
            with self.assertRaisesRegex(ValueError, "workspace profile"):
                clients.verify_return(d, d)
            record["observation"]["usb_plan"] = dict(direct_workspace=True)
            self.assertEqual(clients.verify_return(d, d), record)
            audit.assert_called_with(d, d, clients.DISK_MARKERS, clients.session)
            run.write_text(json.dumps(dict(release=RELEASE, expected_receipts=clients.CHILD_MARKERS)))
            with self.assertRaisesRegex(ValueError, "child profile"):
                clients.verify_return(d, d)
            record["observation"]["efi_clients"]["child"] = {}
            self.assertEqual(clients.verify_return(d, d), record)
            audit.assert_called_with(d, d, clients.CHILD_MARKERS, clients.session)
            run.write_text(json.dumps(dict(release=RELEASE, expected_receipts=clients.TRACE_MARKERS)))
            with self.assertRaisesRegex(ValueError, "trace profile"):
                clients.verify_return(d, d)
            record["observation"]["efi_clients"]["trace_complete"] = True
            self.assertEqual(clients.verify_return(d, d), record)
            audit.assert_called_with(d, d, clients.TRACE_MARKERS, clients.session)
            run.write_text(json.dumps(dict(release=RELEASE, expected_receipts=clients.ORIGIN_MARKERS)))
            with self.assertRaisesRegex(ValueError, "origin profile"):
                clients.verify_return(d, d)
            record["observation"]["efi_clients"]["origin"] = {}
            self.assertEqual(clients.verify_return(d, d), record)
            audit.assert_called_with(d, d, clients.ORIGIN_MARKERS, clients.session)
            run.write_text(json.dumps(dict(release=RELEASE, expected_receipts=clients.TREE_MARKERS)))
            with self.assertRaisesRegex(ValueError, "dependency profile"):
                clients.verify_return(d, d)
            record["observation"]["efi_clients"]["tree"] = {}
            self.assertEqual(clients.verify_return(d, d), record)
            audit.assert_called_with(d, d, clients.TREE_MARKERS, clients.session)
            run.write_text(json.dumps(dict(release=RELEASE, expected_receipts=clients.REFS_MARKERS)))
            with self.assertRaisesRegex(ValueError, "reference profile"):
                clients.verify_return(d, d)
            record["observation"]["efi_clients"]["references"] = {}
            self.assertEqual(clients.verify_return(d, d), record)
            audit.assert_called_with(d, d, clients.REFS_MARKERS, clients.session)
            record["observation"]["smc_timer"] = {}
            with self.assertRaisesRegex(ValueError, "timer profile"):
                clients.verify_return(d, d)
            run.write_text(json.dumps(dict(release=RELEASE, expected_receipts=clients.TIMER_MARKERS)))
            self.assertEqual(clients.verify_return(d, d), record)
            del record["observation"]["smc_timer"]
            with self.assertRaisesRegex(ValueError, "timer profile"):
                clients.verify_return(d, d)
            del record["observation"]["efi_clients"]["references"]
            del record["observation"]["efi_clients"]["tree"]
            del record["observation"]["efi_clients"]["origin"]
            del record["observation"]["efi_clients"]["trace_complete"]
            del record["observation"]["efi_clients"]["child"]
            del record["observation"]["usb_plan"]
            run.write_text(json.dumps(dict(release=RELEASE, expected_receipts=clients.LEGACY_MARKERS)))
            with self.assertRaisesRegex(ValueError, "agent profile"):
                clients.verify_return(d, d)
            del record["observation"]["efi_clients"]["relationships"]
            self.assertEqual(clients.verify_return(d, d), record)
            audit.assert_called_with(d, d, clients.LEGACY_MARKERS, clients.session)
            record["observation"]["efi_clients"]["release"] = "f"*16
            with self.assertRaisesRegex(ValueError, "wrong EFI release"):
                clients.verify_return(d, d)
