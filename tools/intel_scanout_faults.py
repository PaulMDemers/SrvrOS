"""Faults shared by the two fixed Broadwell panel models."""


def check_faults(run, pages):
    for fault, step, commands, pulses in (("command-ram-alias", 27, 0, 0), ("device-me", 35, 0, 0),
                                          ("write-none", 45, 1, 0), ("device-inventory", 51, 1, 0),
                                          ("device-map", 52, 1, 0), ("device-guard", 53, 1, 0),
                                          ("device-read", 53, 1, 0), ("device-write", 53, 1, 0),
                                          ("device-dma-alloc", 54, 1, 0), ("device-dma-high", 55, 1, 0),
                                          ("device-dma-tree", 56, 1, 0), ("device-dma-write", 57, 1, 0),
                                          ("device-down-pending", 58, 1, 0), ("device-down-lost", 59, 1, 0),
                                          ("device-memory", 72, 1, 2)):
        halted = run(fault, 1)
        assert f"progress-fixture step={step} " in halted, fault
        assert f"commands={commands} pulses={pulses} arms=0" in halted
        assert "intel-present:" not in halted and "intel-native-return:" not in halted

    cases = {
        "map": [(0, 0)] * 6,
        "partial": [(0, 500), (2, pages+500)],
        "timeout": [(1, pages), (2, pages)],
        "foreign": [(0, 0)],
        "changed": [(0, 0)],
        "invalidate": [(0, pages), (2, 2*pages)],
        "stride": [(0, 0), (1, pages)],
        "post": [(1, pages), (2, pages)],
        "latch": [(1, pages), (2, pages)],
        "mutate": [(2, pages)],
    }
    for mode, stops in cases.items():
        for number, (arms, stores) in enumerate(stops, 1):
            log = run("device-scanout-" + mode, number)
            step = {"map": 96, "foreign": 97}.get(mode, 99)
            assert f"progress-fixture step={step} " in log, (mode, number)
            if step < 99:
                assert "commands=1 pulses=2 arms=0" in log
            assert f"scanout retained arms={arms} stores={stores}" in log, (mode, number)
            assert "intel-native-scanout: stage=9" not in log and "released=1 bar_retired=" not in log
    print("PASS Air peer isolation, scanout round trip, frame wrap and", sum(map(len, cases.values())), "display faults")
