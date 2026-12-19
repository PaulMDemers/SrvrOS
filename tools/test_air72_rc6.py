"""Exercise the Air boot graphics policy with both supported blitter states."""
import subprocess
import sys


for fixture in ("air-enabled", "disabled"):
    for case, count in (("pass", 1), ("rc6-profile", 18), ("idle-capture-mismatch", 5),
                        ("idle-apply-mismatch", 5), ("rc6-drift", 5), ("rc6-lost", 5)):
        for index in range(1, count+1):
            result = subprocess.run([sys.argv[1], case, str(index), fixture], timeout=30,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            assert result.returncode == 0, (fixture, case, index, result.stdout[-360:])
            text = result.stdout
            if case == "pass":
                assert text.count("intel-idle-engine:") == 5
                assert text.count("saved=0x40 applied=0xa at_return=0 restored=0") == 5
                assert "captured=31 attempted=31 verified=31 persisted=0 returned=0" in text
            elif case != "rc6-lost":
                assert "intel-wake-summary:" in text and "intel-idle-change:" in text
    if sys.argv[2:] == ["home"]:
        result = subprocess.run([sys.argv[1], "power-control", "1", fixture], timeout=30,
                                capture_output=True, text=True, check=True)
        assert "captured=0 attempted=0 verified=0" in result.stdout
        assert "intel-present: stop=restored" in result.stdout
    print("PASS", fixture, "39 graphics idle policy cases including rollback and lost stores")
