---
name: srvros-device-bringup
description: Plan or qualify native SrvrOS hardware on a new Ubuntu unit or extend an existing device profile, including first boot, desktop responsiveness, sleep and persistent Home trials.
---

Start with the [bringup standard](../../../docs/device-bringup.md) and the
[unit index](../../../docs/machines/README.md). Identify the physical unit
and read its current handoff. For a possible return, use the
[trial return skill](../srvros-trial-return/SKILL.md) first. Resume from the
last verified dependency. Preserve the installed fallback and failed evidence.

1. Check the actual branch, source, pins and overlapping work using
   [coordination](../../../docs/agent-coordination.md). Use the
   [template](../../../docs/machines/TEMPLATE.md) for a new unit.
2. Write down one question, the smallest change, expected evidence, stop
   condition and return path. Separate hardware identity from shared code.
   Never copy another unit's permissions, UUID, firmware gates or results.
3. For desktop work, establish [timing](../../../docs/device-latency.md)
   before changing scheduling or gain. Distinguish a completed flip from
   a responsive cursor. Keep controller service changes independently gated.
4. For authorized trials, follow [Ubuntu setup](../../../docs/ubuntu-device-agent-setup.md)
   and the exact unit recipe. Rehearse the staged bytes, save the durable
   handoff and make the checklist available through reboot. Stop before
   installation or boot if identity, recovery, rehearsal or authorization
   is unresolved. Planning and documentation alone require no physical run.
5. Report host, VM, native and recovery results separately. Preserve the
   first failed check and any unavailable observations. Update the unit
   ledger with source, release, evidence, limits and the next question.
