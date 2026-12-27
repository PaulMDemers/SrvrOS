import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import pro112_pcie_observe as obs


def boot(messages, key="a"):
    return [json.dumps(dict(_BOOT_ID=key*32, MESSAGE=m)) for m in messages]


PROFILE = [obs.BOOT+"7", *obs.MARKERS]
FAULT = ("DMAR: [DMA Read NO_PASID] Request device [02:00.0] fault addr "
         "0x8000000001019000 [fault reason 0x05] denied")


class Observation(unittest.TestCase):
    def test_only_page_candidates(self):
        records = boot(PROFILE+[FAULT, FAULT.replace("Read", "Write")])
        report = obs.journal(records)
        self.assertEqual(report["matching_boots"], 1)
        self.assertEqual(report["other_or_unparsed"], 0)
        self.assertFalse(report["exact_address_proven"])
        self.assertEqual(report["requester_fault_pages"],
                         [dict(direction=d, page="0x8000000001019000", reason="0x05")
                          for d in ("Read", "Write")])

    def test_missing_or_ambiguous_boot(self):
        for index in range(len(PROFILE)):
            with self.subTest(index=index):
                split = boot(PROFILE[:index]+PROFILE[index+1:]+[FAULT])+boot([PROFILE[index]], "b")
                with self.assertRaises(ValueError):
                    obs.journal(split)
                duplicate = boot(PROFILE+[PROFILE[index], FAULT], "b")
                report = obs.journal(boot(PROFILE)+duplicate)
                self.assertEqual(report["boots_seen"], 2)
                self.assertEqual(report["matching_boots"], 1)
                self.assertEqual(report["other_or_unparsed"], 1)
                self.assertFalse(report["requester_fault_pages"])

    def test_other_evidence_stays_visible(self):
        other = [FAULT.replace("02:", "03:"), FAULT.replace("02:", "0001:02:"),
                 FAULT.replace("NO_PASID", "PASID 0x1"), FAULT.replace("9000", "9008"),
                 "AER: TLP Header: 40000001 00000003 a060043c 00000000",
                 "DMAR: fault overflow", "IOMMU fault", "fault addr 0x1019000"]
        report = obs.journal(boot(PROFILE+other))
        self.assertEqual(report["other_or_unparsed"], len(other))
        self.assertFalse(report["requester_fault_pages"])
        for malformed in ('{}', '[]', 'null', boot([[1, 2]])[0], boot(["text"], "z")[0]):
            with self.assertRaises(ValueError):
                obs.journal(boot(PROFILE)+[malformed])

    @patch.object(obs, "profile", side_effect=[{}, {"changed": True}])
    @patch.object(obs.subprocess, "run")
    def test_profile_change(self, run, profile):
        run.return_value.stderr = ""
        run.return_value.stdout = "\n".join(boot(PROFILE))
        with self.assertRaises(ValueError):
            obs.ubuntu()
        self.assertNotIn("-k", run.call_args.args[0])
        self.assertIn("_TRANSPORT=kernel", run.call_args.args[0])

    @patch.object(obs.pro112_efilog, "verify")
    def test_checkpoints_not_transactions(self, verify):
        with tempfile.TemporaryDirectory() as folder:
            session = Path(folder)/"session-0006632cf2c665c7-00"
            session.mkdir()
            (session/"boot.log").write_text("pro112-efipci: release=0x6e16d02b5a964d92 valid=1\n"
                                            "pro112-efilog: complete=1\n")
            host = dict(requester="00:00.0", packet="MWr")
            verify.return_value = dict(decoded=host, pre_limine=dict(decoded=host))
            report = obs.archives([session])
            self.assertEqual(report["distinct_decodes"], [host])
            self.assertFalse(report["freshness_proven"])
            self.assertEqual(report["card_memory_candidates"], 0)
            self.assertEqual(report["paired_checkpoints"], 2)
            verify.return_value["decoded"] = dict(requester="02:00.0", packet="CplD")
            self.assertEqual(obs.archives([session])["card_memory_candidates"], 0)
            verify.return_value["decoded"]["packet"] = "MRd"
            self.assertEqual(obs.archives([session])["card_memory_candidates"], 1)
            with self.assertRaises(ValueError):
                obs.archives([session, session])
