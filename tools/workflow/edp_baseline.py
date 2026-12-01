"""Frozen jobs for the isolated inherited-display experiment."""
import sys


def jobs(dependencies, *, guarded=False, drain=False, alias_flip=False, peer_dma=False, peer_graphics=False,
         fresh_range=False):
    image = ("build/intel-edp-peer-dma/srvros.elf" if peer_dma else
             "build/intel-edp-alias-flip/srvros.elf" if alias_flip else
             "build/intel-edp-span-drain/srvros.elf" if drain else "build/intel-edp-baseline/srvros.elf")
    host = ["build/tests/intel-bdw-edp-baseline", "build/tests/intel-bdw-edp", "build/tests/boot-edp-pci-hold"]
    stage = [image, "build/initramfs.tar", "build/limine-binary/BOOTX64.EFI"]
    build = dict(name="edp-image", argv=["make", "-j2", *stage[:2], "build/limine-binary/.ready"], inputs=dependencies,
                 outputs=stage, cache=False, timeout=1800)
    fixtures = dict(name="edp-host", argv=["make", "test-intel-bdw-edp-baseline", "test-intel-bdw-edp", "test-boot-edp-pci-hold"],
                    inputs=dependencies, outputs=host, cache=False, timeout=180)
    cache_binary = "build/tests/intel-cache-probe"
    build_cache = dict(name="edp-cache-build", argv=["make", cache_binary], inputs=dependencies,
                       outputs=[cache_binary], cache=False, timeout=180)
    cache = dict(name="edp-cache", argv=[cache_binary, "edp-uc"], inputs=[cache_binary],
                 outputs=[], cache=False, timeout=30)
    checks = dict(name="edp-receipt-sanitizers",
                  argv=[sys.executable, "-m", "unittest", "-v", "test_intel_edp_baseline"],
                  env={"PYTHONPATH": "tools"}, inputs=dependencies,
                  outputs=[], cache=False, timeout=180)
    guard_checks = [dict(name="edp-aperture-guard", argv=["make", "test-vmm-reserved-guard"],
                         inputs=dependencies, outputs=[], cache=False, timeout=180)] if guarded else []
    drain_checks = [dict(name="edp-remapper-drain", argv=["make", "test-intel-vtd-drain", "test-boot-edp-span-drain"],
                         inputs=dependencies, outputs=[], cache=False, timeout=180)] if drain or peer_graphics else []
    flip_checks = [dict(name="edp-alias-flip", argv=["make", "test-intel-bdw-primary-flip", "test-boot-edp-alias-flip"],
                        inputs=dependencies, outputs=[], cache=False, timeout=240),
                   dict(name="edp-alias-receipt", argv=[sys.executable, "-m", "unittest", "-v", "test_intel_edp_alias_flip"],
                        env={"PYTHONPATH": "tools"}, inputs=dependencies,
                        outputs=[], cache=False, timeout=30)] if alias_flip else []
    peer_checks = [dict(name="edp-peer-cache", argv=[cache_binary, "edp-early"], inputs=[cache_binary],
                        outputs=[], cache=False, timeout=30),
                   dict(name="edp-peer-q35", argv=["make", "test-intel-peer-pci-hold", "test-intel-peer-dma-control",
                        "test-intel-peer-dma-tables", "test-intel-peer-dma-q35"],
                        inputs=dependencies, outputs=[], cache=False, timeout=240),
                   dict(name="edp-peer-receipt", argv=[sys.executable, "-m", "unittest", "-v", "test_intel_edp_peer_dma"],
                        env={"PYTHONPATH": "tools"}, inputs=dependencies, outputs=[], cache=False, timeout=30)] if peer_dma else []
    survey_checks = [dict(name="edp-whole-ggtt", argv=["make", "test-scanout-transfer"],
                          inputs=dependencies, outputs=[], cache=False, timeout=180)] if fresh_range else []
    return dict(development=[fixtures, build_cache, cache, build],
                qualification=[fixtures, build_cache, cache, checks, *guard_checks, *drain_checks, *flip_checks,
                               *peer_checks, *survey_checks, build])
