"""Cross-check passive BCM4360 core routing and D11 DMA capability.

This establishes the backplane target only. Neither receipt contains a
PCIe transaction or a requester-specific remapping observation.
"""
import argparse
from pathlib import Path

from pro112_binding import require
from pro112_erom import decode
from pro112_query import verified_inputs


def check_client_window(layout, sample):
    require(sample["dma64_bit"] and int(sample["iost"], 16) & 0x1000 and
            sample["ccinfo"]["windows"]["70"] == "0x18101000" and
            sample["ccinfo"]["windows"]["80"] == "0x18001000",
            "D11 DMA64 capability or wrapper not observed")
    # The ordinary profile checks revision and register pages. Also check
    # the entire extended address and size, port and unique responder.
    owners = []
    for component in layout["components"]:
        for region in component["regions"]:
            if region["base"] + region["size"] > 1 << 63:
                owners.append((component["core"], component["revision"], region))
    expected = dict(kind=0, port=1, base=1 << 63, size=1 << 63)
    require(owners == [("0x83c", 1, expected)], "ambiguous PCIe Gen2 client window")


def verified_dma_inputs(erom, clock):
    evidence, words = verified_inputs(erom, clock)
    check_client_window(decode(words), evidence["d11clock"])
    return words


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("erom", type=Path)
    parser.add_argument("clock", type=Path)
    args = parser.parse_args()
    verified_dma_inputs(args.erom, args.clock)
    print("PASS D11 IOST 0x1008, PCIe Gen2 rev 1 port 1 owns [2^63, 2^64). "
          "No PCIe DMA address observed.")
