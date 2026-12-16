"""Each actual-core process owns its terminal exclusion state independently."""
from pathlib import Path
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]
OWNED_PAGE_MODES = ("owned-no-grant", "owned-short-import", "owned-vacant", "owned-populated", "owned-before-loss",
                    "owned-rollback-loss", "owned-invalidation", "owned-plane-moved", "owned-mmio-roundtrip", "owned-mmio-wrong-page",
                    "owned-mmio-no-l3", "owned-mmio-widi-loss", "owned-mmio-port-loss", "owned-mmio-wrong-backing", "owned-mmio-rollback-backing",
                    "owned-mmio-reader-loss", "owned-mmio-premature-widi-response", "owned-mmio-rollback-fuse", "owned-mmio-cursor", "owned-mmio-sprite",
                    "owned-mmio-retire-pte", "owned-mmio-reopen-pte", "owned-mmio-release-timeout",
                    "owned-mmio-reopen-owner", "owned-mmio-bcs-busy", "owned-mmio-admission-drift",
                    "owned-mmio-rollback-early-open", "owned-mmio-parked-queues", "owned-mmio-l3-before-widi",
                    "owned-mmio-l3-across-widi", "owned-mmio-l3-after-widi", "owned-mmio-l3-before-engines",
                    "owned-mmio-l3-before-widi-response", "owned-mmio-acquire-reopen",
                    "owned-mmio-l3-stale-closed", "owned-mmio-l3-widi-edge")
OWNED_PAGE_MODES += ("owned-mmio-admission-reset", "owned-mmio-acquire-reset", "owned-mmio-store-reset",
                     "owned-mmio-unreadable-reset", "owned-mmio-rollback-reset", "owned-mmio-reopen-reset")
OWNED_PAGE_MODES += ("tiled-flip", "tiled-flip-wrong-pixels", "tiled-flip-retained", "tiled-flip-stale-translation",
                     "tiled-flip-gpu-only", "tiled-flip-reader-pending")
OWNED_PAGE_MODES += ("gpu-only-alias-before-store", "gpu-only-alias-after-restore")
OWNED_PAGE_MODES += ("runtime-flip-alternate", "runtime-flip-reader-timeout", "runtime-flip-retirement-polls",
                     "runtime-flip-uncertain", "runtime-flip-lease-lost", "runtime-flip-lease-lost-at-clock")
OWNED_PAGE_MODES += ("runtime-flip-requeued", "runtime-flip-reverted", "runtime-flip-retirement-revert")
OWNED_PAGE_MODES += ("desktop-flip-wrong-alias", "desktop-flip-alias-lost", "desktop-flip-no-visibility")
OWNED_PAGE_MODES += ("desktop-flip-reacquire", "desktop-flip-retained", "desktop-flip-gpu-only")
OWNED_PAGE_MODES += ("driver-transfer-roundtrip", "driver-transfer-provider-refused", "driver-transfer-unverified",
                     "driver-transfer-seed-scope-lost", "driver-transfer-loan-replaced")
OWNED_PAGE_MODES += tuple(f"fenced-flip-{mode}" for mode in (
    "roundtrip", "no-grant", "prior-reader-pending", "front-tail", "owner-after-map",
    "map-tail-drift", "fence-drift", "owner-after-visible", "bad-padding", "pre-arm-loss", "wrong-mapping", "stale-image",
    "reader-pending", "uncertain-return", "restore-invisible",
    "surface-air", "surface-peer-pending", "surface-peer-l3-too-early", "surface-no-l3",
    "surface-peer-media-restart", "surface-root-after-return", "late-root-loss", "peer-before-arm", "peer-before-return", "foreign-plane-root",
))
OWNED_PAGE_MODES += tuple(f"existing-flip-{mode}" for mode in (
    "roundtrip", "no-grant", "changed-tail", "wrong-mode", "cpu-refused", "forward-refused", "stale-image", "uncertain-return",
    "prior-reader-pending", "prior-retirement-drift", "reader-pending", "lost-owner", "restore-invisible",
))
OWNED_PAGE_MODES += (
    "boot-page-roundtrip", "boot-page-no-port", "boot-page-no-proxy", "boot-page-no-firmware",
    "boot-page-no-prior", "boot-page-no-alias", "boot-page-stale-proof", "boot-page-overlap", "boot-page-front-drift",
    "boot-page-epoch-lost", "boot-page-cache-lost", "boot-page-clock-expired", "boot-page-foreign-pte",
    "boot-page-uncertain-store", "boot-page-stale-forward", "boot-page-stale-rollback", "boot-page-rollback-alias-lost",
    "boot-page-writer-pin-lost", "boot-page-rollback-pin-lost",
    "boot-page-baseline-bar2-pin-lost", "boot-page-forward-bar2-pin-lost", "boot-page-restored-bar2-pin-lost",
    "boot-page-invalidate-not-zero", "boot-page-invalidate-not-posted", "boot-page-invalidate-uncertain",
    "boot-page-reissued-before-store", "boot-page-reissued-before-post",
    "boot-page-store-requester-lost", "boot-page-rollback-completion-lost",
    "boot-page-invalidate-requester-lost", "boot-page-post-completion-lost",
    "boot-page-no-peer-drain", "boot-page-rollback-peer-pending",
)
OWNED_PAGE_MODES += tuple(f"boot-drain-{mode}" for mode in (
    "roundtrip", "air-capture", "no-parent", "no-effect", "ambiguous-request", "lost-ticket",
    "reissued-before-request",
    "stale-l3", "no-l3", "widi-open", "target-drift", "plane-drift", "delayed-return",
    "ambiguous-return", "stuck-return", "expired", "late-parent-loss", "separate-windows",
    "request-clock-expired", "release-clock-expired",
    "driver-roundtrip", "driver-occupied", "driver-unowned", "driver-firmware", "driver-target-drift",
    "driver-frozen", "driver-range-drift", "driver-bind-roundtrip", "driver-bind-lost", "driver-bind-stale",
    "driver-bind-no-l3", "driver-bind-partial-range", "occupied-roundtrip", "occupied-foreign", "occupied-no-l3", "occupied-widi",
    "occupied-no-firmware", "occupied-lost", "occupied-stale", "occupied-drain", "occupied-air", "occupied-no-provider",
    *("inherited-window-bar-"+case for case in
      ("ram","integrated","external","old","future","ticket","epoch","root","loan","generation","pin","early-l3")),
    "inherited-window-ok", "inherited-window-stale", "inherited-window-rollback",
    "inherited-window-peer", "inherited-window-lost", "inherited-window-post", "inherited-window-baseline",
    "inherited-roundtrip", "inherited-wrong-backing", "inherited-wrong-proof", "inherited-no-engine",
    "inherited-store-clock-expired", "inherited-invalidate-clock-expired",
    "inherited-no-l3", "inherited-no-firmware", "inherited-lost", "inherited-stale", "inherited-air", "inherited-no-provider",
    "inherited-forward-invalidate-lost", "inherited-rollback-invalidate-lost",
    "inherited-peer-write-pending", "inherited-peer-proof-lost",
    "inherited-l3-before-engine", "inherited-l3-after-engine",
    "inherited-firmware-returned", "inherited-proxy-returned",
    "inherited-no-alias-hold", "inherited-alias-lost", "inherited-short-proof", "inherited-overlap-tail",
    "inherited-drain", "inherited-drain-wrong-backing", "inherited-drain-air",
    "inherited-drain-missing-hold", "inherited-drain-alias-lost", "inherited-drain-reopen-loss",
    "inherited-drain-no-provider", "inherited-drain-widi", "inherited-drain-no-l3",
    "inherited-drain-reset", "inherited-drain-late-reset",
    "inherited-drain-render-reset-ack", "inherited-drain-late-media-reset-ack",
    "inherited-drain-l3-narrow-open", "inherited-drain-l3-narrow-held", "inherited-drain-l3-slice-off",
    "inherited-drain-l3-unposted", "inherited-drain-l3-steering-lost",
    "inherited-drain-l3-before-prefetch", "inherited-drain-l3-after-prefetch",
    "inherited-drain-l3-before-gam-idle",
    "inherited-drain-missing-peer", "inherited-drain-peer-pending", "inherited-drain-peer-expired",
    "inherited-drain-peer-firmware-returned", "inherited-drain-peer-proxy-reopened",
    "surface-roundtrip", "surface-short-loan", "surface-air", "surface-no-owner", "surface-wrong-stride",
    "surface-owner-lost", "surface-no-l3", "surface-admit-tail", "surface-held-tail",
    "surface-front-tail", "surface-return-tail", "surface-reopen-owner-lost", "surface-held-clock",
    "surface-replaced-loan", "surface-missing-peer", "surface-peer-pending", "surface-peer-firmware-returned",
    "surface-peer-proxy-reopened", "surface-peer-tail-moved",
    "surface-peer-l3-too-early", "surface-peer-l3-after-retirement",
    "surface-peer-media-restart", "surface-peer-gam-restart",
    "surface-hold-missing-proxy", "surface-hold-no-firmware", "surface-hold-no-proxy",
    "surface-hold-firmware-lost-during-l3", "surface-hold-firmware-replaced", "surface-hold-proxy-replaced-on-return",
    "surface-hold-missing-peer", "surface-hold-no-peer", "surface-hold-peer-lost-during-l3",
    "surface-hold-peer-replaced", "surface-hold-peer-replaced-on-return",
    "upper-roundtrip", "upper-missing-gpu-reader", "upper-missing-peer-hold", "upper-peer-pending",
    "upper-no-l3", "upper-stale-forward", "upper-stale-rollback", "upper-peer-replaced",
    "upper-peer-replaced-on-return", "upper-missing-completion", "upper-owner-changed",
    "upper-early-l3", "upper-fresh-l3", "upper-gam-restart", "upper-late-pending",
    "inherited-owner-at-clock", "inherited-late-pending", "occupied-late-pending", "relinquished-late-pending", "driver-bind-late-pending",
))
OWNED_PAGE_MODES += tuple(f"boot-drain-fenced-surface-{mode}" for mode in (
    "roundtrip", "missing-peer", "peer-pending", "peer-l3-too-early", "peer-l3-after-retirement",
    "peer-media-restart", "peer-gam-restart",
    "hold-peer-lost-during-l3", "held-tail", "return-tail", "fence-drift",
    "final-clock-expired", "final-ticket-replaced", "final-peer-at-clock",
    "root-missing", "root-wrong-unit", "root-before-request", "root-old-generation", "peer-root-replaced", "root-after-return",
))
OWNED_PAGE_MODES += tuple(f"boot-range-{mode}" for mode in (
    "roundtrip", "copy", "foreign-driver", "outside", "firmware", "no-scratch", "unmapped",
    "foreign-original", "no-prior", "foreign-proof", "front-drift", "scratch-drift", "stale-rollback",
))
OWNED_PAGE_MODES += tuple(f"boot-alias-bind-{mode}" for mode in (
    "roundtrip", "no-scope", "permanent-proof", "active-reader", "firmware-open", "short-proof",
    "overlap-tail", "no-extent", "scope-lost", "stale-rollback", "restore-scope-lost",
))
OWNED_PAGE_MODES += tuple(f"boot-seed-{mode}" for mode in (
    "roundtrip", "no-range", "no-authority", "occupied", "uncertain", "stale", "front-drift", "close-drift", "partial-range",
))
OWNED_PAGE_MODES += tuple(f"boot-seed-alias-{mode}" for mode in (
    "roundtrip", "no-yield", "short-proof", "overlap", "changed-pte", "yield-lost", "stale", "partial-range",
))
OWNED_PAGE_MODES += tuple(f"boot-drain-relinquished-{mode}" for mode in (
    "roundtrip", "air", "no-yield", "no-l3", "yield-lost", "reopen-loss", "partial-range",
))
OWNED_PAGE_MODES += tuple("private-frame-" + model + case for model in ("", "air71-") for case in
                          ("good", "refused", "lost", "flush", "pixel", "padding", "tail", "late"))
OWNED_PAGE_MODES += tuple("managed-vm-"+mode for mode in (
    "roundtrip", "directory", "guard", "result", "owner", "loss", "write", "restore", "flush"))
MODES = list(OWNED_PAGE_MODES) + """normal missing invalid failed-open clock-open stuck-open deadline-open
post-open-clock source-open changed-first changed-last pool-exhausted poison-open
input-mutation reentry source-live clock-live poison-live regress-live failed-close
clock-close changed-close full-buffers linear-tail partial-write pending-readers reuse
capacity last-aperture-page one-page one-page-air partial-restore lost-mapped-owner other-pin
one-page-before-change one-page-apply-change one-page-restore-snapshot one-page-restore-clock
linear-tail-original-change tiled-tail tiled-tail-partial tiled-tail-no-owner tiled-tail-invalid-original
tiled-tail-high-ram
pte-store-late-alias pte-store-restore-late-alias pte-store-deadline pte-store-restore-deadline
pte-store-late-deadline pte-store-restore-late-deadline pte-store-cache pte-store-alias
pte-store-foreign pte-store-restore-cache pte-store-restore-alias pte-store-restore-foreign
pte-store-invalidate pte-store-restore-invalidate
firmware-page-air reservation-clean reservation-removed reservation-promote-clock reservation-promote-provider reservation-fault reservation-stale-original boot-framebuffer one-page-no-boot-fence pte-store-aperture pte-store-restore-aperture pte-store-restore-guard-epoch""".split()

for failure in ("sa-preflight", "sa-no-write", "sa-uncertain", "sa-lost-hold", "sa-expired",
                "pre-store-widi", "sa-store-widi", "sa-post-widi", "sa-post-engine", "sa-post-l3", "sa-post-plane", "sa-read-error", "sa-bad-post", "widi-open", "widi-idle", "slice-mask","plane-off","plane-moved","queued-flip","engine-reset-reason","l3-steering","l3-unposted","l3-off","l3-power-lost","register-alias", "no-block", "lost-block", "media-busy", "engine-go", "gam-busy", "l3-unblock",
                "gam-request", "gam-response"):
    MODES.extend((f"pte-store-{failure}", f"pte-store-restore-{failure}"))
MODES.extend(f"pte-store-{client}-before-request" for client in
             ("rcs", "vcs0", "vcs1", "bcs", "vecs", "widi", "l3"))
MODES.extend(f"pte-store-engine-early-ack-{i}" for i in range(5))
MODES.extend(("pte-store-unfilled-l3", "pte-store-widi-early-ack", "pte-store-changed-policy", "pte-store-widi-reopened","pte-store-air-post-reset","pte-store-stale-l3","pte-store-missing-l3",
              "pte-store-frozen-request","pte-store-uncertain-request","pte-store-restore-new-block", "pte-store-restore-retirement-block"))

MODES.extend(f"unblock-{failure}" for failure in
             ("uncertain-release", "unsettled-l3", "widi-open", "widi-stuck", "still-held", "read-failed", "frozen-release", "engine-stuck", "l3-steering","l3-unposted","l3-off","l3-power-lost", "display-changed"))

for phase in ("pte-store-", "pte-store-restore-", "unblock-"):
    for slice_id in range(2):
        for bank in range(4):
            MODES.extend((f"{phase}l3-narrow-{slice_id}-{bank}", f"{phase}l3-missing-{slice_id}-{bank}"))
MODES.append("unblock-engine-reset-reason")
OWNED_PAGE_MODES += ("ggtt-table-survey",)
MODES.append("ggtt-table-survey")

class TransferTests(unittest.TestCase):
    def test_actual_core(self):
        for mode in MODES:
            with self.subTest(mode=mode):
                run = subprocess.run([str(ROOT/'build/tests/scanout-transfer'), mode],
                                     capture_output=True, text=True, timeout=10)
                self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
                self.assertIn('PASS', run.stdout)

if __name__ == '__main__':
    unittest.main()
