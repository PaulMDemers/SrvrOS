---
name: srvros-trial-return
description: Collect or replay evidence from a recorded SrvrOS native laptop trial after Ubuntu returns, including a “back” from an outstanding trial.
---

Recover the exact run directory from the unit's pre-boot handoff. If two
runs could be outstanding, reconcile the model, release and workspace UUID
before choosing one. Select the collector by the files the launcher wrote.
An already installed release can mean the user has returned. Check the boot
ID and receipts before attempting another launch.

- **Standard record** with `run.json` and an inline pre-boot session list
  or `workspace-before.json`. From SrvrOS, run `tools/trial collect RUN --save`
  on a mounted USB workspace. Replay with `tools/trial collect RUN --archive`.
  Compare two returns with `tools/trial compare RUN_A RUN_B` and follow
  the per-check links for the first difference and the recovery results.
- **Air observer record** with `before.json`, `installed.json` and `observer.json`.
  Follow the [Air collection steps](../../../docs/ubuntu-device-agent-setup.md#air-observer-returns)
  when that workspace helper is available. Reuse a verified `after.json` on
  replay. Check every new session against its own exit snapshot. Distinguish
  a smooth drag from a successful reopen and a whole-session timing pass.
  A long gap before a poll can include a pause or a save. Check timestamps
  and ask about the motion before assigning a cause.
- **Unattended filesystem-confidence batch**. Use the collector in
  `tools/hardware_test.py`.

The [device guide](../../../docs/ubuntu-device-agent-setup.md#7-test-return-and-collect)
describes these routes and the exit codes.

For a recorded pointer or display timing experiment, select the
[latency decoder](../../../docs/device-latency.md#choose-the-decoder) by log
marker after collection. Keep timing coverage separate from recovery evidence.

Read each finding against the intended test. A verified exit snapshot shows
that the final bytes were captured. For Wi-Fi, use the recipe's verifier to
distinguish association, data transfer and teardown. For display scaling,
distinguish the firmware-selected hint from saved Settings and the actual
startup scale. Pair checks such as keypresses, pointer alignment and
audible sound with the operator's observations. If a trial stopped early,
record the last proved stage, the outstanding checks and the recovery
evidence in the unit handoff. Preserve diagnostic failures on retries.
