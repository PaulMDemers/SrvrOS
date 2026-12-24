"""Synthetic pre-Limine records. A quiet inventory never authorizes a transfer."""
from pathlib import Path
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


def log(native=True):
    values = [0x11000e, 0x70110043, 0x08100006, 0x123c10, 0x10110143, 0x11000e, 0x13c10001, 0x8000, 0x2000]
    header = f"pro112-eficlients: release=0x{RELEASE} checked=21 closed=21 iommu=0 watchdog=1"
    lines = [header+" authority=none"]
    for rid, present, modes in [(512, native, 0), (226, native, 8), (251, False, 0), (160, True, 48),
                                (1024, True, 16), (228, True, 2)]:
        flags = modes if present else 0
        lines.append(f"pro112-eficlients: rid={rid} present={int(present)} entries={int(bool(flags))} "
                     f"opens={int(bool(flags))} modes={flags}")
    lines.append(f"pro112-efipci: release=0x{RELEASE} valid={int(native)}"+
                 "".join(f" {k}=0x{v if native else 0:016x}" for k, v in zip(FIELDS, values))+
                 f" extended={int(native)}")
    if native:
        lines.append("pro112-fwmap: phase=0 cpu=0 smi=13 us=10000")
    return "\n".join(lines)


class Clients(unittest.TestCase):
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

    def test_vm_never_matches_card(self):
        self.assertEqual(clients.vm(log(False), RELEASE)["checked"], 21)
        for bad in [log(), log(False)+"\npro112-fence: writes=1", log(False).replace("closed=21", "closed=20")]:
            with self.assertRaises(ValueError):
                clients.vm(bad, RELEASE)

    def test_release_and_helper_required(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(clients, "inventory_return") as audit:
            d = Path(tmp)
            (d / "run.json").write_text('{"release":"'+RELEASE+'"}')
            (d / RELEASE).mkdir()
            manifest = d / RELEASE / "manifest.json"
            manifest.write_text('{"sha256":{}}')
            record = dict(observation=dict(efi_clients=dict(release=RELEASE)))
            audit.return_value = record
            with self.assertRaisesRegex(ValueError, "missing EFI"):
                clients.verify_return(d, d)
            manifest.write_text('{"sha256":{"loader/P112PCI.EFI":"digest"}}')
            self.assertEqual(clients.verify_return(d, d), record)
            audit.assert_called_with(d, d, clients.MARKERS, clients.session)
            record["observation"]["efi_clients"]["release"] = "f"*16
            with self.assertRaisesRegex(ValueError, "wrong EFI release"):
                clients.verify_return(d, d)
