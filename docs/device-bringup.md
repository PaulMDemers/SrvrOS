# Native device bringup standard

Use this process for a new unit or a new capability on an existing unit.
**Give each boot one question, a way to answer it and a way back.** Start
with the first dependency lacking evidence on this unit. Keep a working
configuration available while developing the next feature.

| Need | Use |
| --- | --- |
| Identify the unit and its last working release | [Machine index](machines/README.md) and [record template](machines/TEMPLATE.md) |
| Find shared work and ownership | [Coordination](agent-coordination.md) and [driver references](hardware-references/README.md) |
| Build, rehearse, install or collect | [Ubuntu procedure](ubuntu-device-agent-setup.md) and the unit's exact recipe |
| Investigate responsiveness | [Input and display timing](device-latency.md) |
| Compare physical coverage | [Compatibility matrix](device-compatibility.md) |

## Progression

These numbers describe dependencies for new work. Preserve the names and
phase numbers of existing unit projects. Parallel features such as Wi-Fi can
remain experimental while an offline desktop progresses. Record why a check
is inapplicable, deferred or blocked. A later result never fills a missing
earlier check by implication.

| Stage | Question and smallest useful trial | Evidence to keep before expanding scope |
| --- | --- | --- |
| 0. Inventory | What does the recovery OS actually drive? Capture Linux topology, firmware, display route, input descriptors, controllers, power and codecs. | Exact unit and board, supported driver matches, original or replaced parts, failed reads, missing drivers and chosen fallback. |
| 1. Recovery and console | Can we boot and get back with no working input? Rehearse a one-shot RAM console in a VM with input absent. Check a second boot selects recovery. Then try the native console. | Verified fallback and independent backup, visible stage marker, actual return and consumed boot selection. Prove workspace discovery separately before enabling writes. |
| 2. Input and evidence | Can we type, point and retain a report? Enumerate controller, hub and endpoints. Exercise keyboard, then raw pointer, then both under workspace activity. | Descriptor and report sizes, transfer errors, press/release, motion and scroll, clean controller handback. Verify a release-matched saved report and unchanged prior files. |
| 3. Interactive desktop | Can someone use the fallback display and exit cleanly? Type, drag, scroll, launch and close apps, save and reopen a disposable document. | Actual mode and scale, operator observations, [baseline timing](device-latency.md), file contents, exit and console return. Keep a RAM-only path if storage is blocked. |
| 4. Services | Which providers can coexist? Add one route at a time, then run the accepted set together in Home. | Check brightness and actual sound, temperatures, fans, AC transitions and networking as applicable. Record startup, use, failure handling and shutdown for each. Keep offline Home available. |
| 5. Presentation | Can we change the displayed surface and restore it? Observe first, prove private buffer ownership, flip once and restore, alternate two buffers, then integrate with deskd. | Original route, mappings and owner, sequence and latch counts, missed refreshes, input timing under load, restoration and clean handback. Retain fallback presentation. |
| 6. Power | Does a second sleep work in the same session? Start from an idle recoverable profile. Exercise two complete sleep/wake cycles, then exit. | Distinguish lock, display blanking, actual sleep and reboot. After **each** wake repeat input, flips, audible playback and enabled service checks. Record restored resources and final exit. |
| 7. Persistent use | Can the combined profile survive sustained use and another boot? Exercise disposable media first, then the intended USB profile. | Save changed settings and a document, restart, verify both and prior data. Exercise account separation and switching where supported. Record workload duration, late input, teardown and recovery. |

For a desktop without a lid, use its supported power transition. A RAM sleep
result covers that RAM profile only. Keep installed storage awake until its
I/O, flush and resume path is independently qualified. Internal installation
is separate work. Neither a removable workspace nor a USB installation
requires changing the internal OS.

## One trial from start to finish

1. **Collect first.** Match the unit, boot ID, workspace, installed release and
   outstanding handoff. If a run might have returned, follow the
   [return skill](../.agents/skills/srvros-trial-return/SKILL.md) before staging.
   Use the original launcher's collector. Keep failed attempts.
2. **Choose the experiment.** Record the last working payload, one change,
   expected observations, abort condition and fallback. Fetch and inspect
   main, pins, other unit records and open work. Put the bounded objective
   in the unit record. Follow [coordination](agent-coordination.md).
3. **Test without risking the host.** Start read-only. Reproduce a failure
   in a host fixture and test rejection of a wrong device or invalid state.
   Exercise cleanup after partial initialization. Keep shared mechanisms
   separate from board matches. A similar model supplies test ideas only.
   Prove ownership before writes or DMA. Leave optional AML probes out of
   ordinary startup.
4. **Rehearse the actual bits.** Build one matched candidate. Check its
   manifest and hashes, then boot that exact stage with disposable media.
   Exercise the relevant missing-device or failure case and recovery.
   A changed kernel, archive or configuration needs a new rehearsal.
   Use the [manifest workflow](device-workflow.md) only for profiles it
   supports. Keep one harness active per checkout.
5. **Prepare the handoff.** Preserve known-good recovery outside `build/`.
   Save the [local run record](agent-coordination.md#evidence-and-checkpoints)
   including the previous session list and recovery state. Verify local
   authorization, actual media identity and Ubuntu default before a one-shot
   boot. Show the complete attended checklist in the guest or confirm it
   was captured before reboot. Unattended runs need visible progress and
   saved results. Arrange an early startup snapshot and a final receipt so
   rotating logs cannot erase the only proof of initialization.
6. **Close the loop.** On return check the new boot ID, one-shot state,
   source, exact release and new session. Archive original bytes before
   replay. Compare prior files, expected changes, filesystem integrity,
   release of resources and the operator's observations. Keep raw data and
   recovery outside Git. Add only a sanitized result to the unit record.

## Deciding what to do next

| Observation | Next action |
| --- | --- |
| No receipt, stale session, halt or unexpected reboot | Preserve the last marker or photograph and check recovery. Restore observability before another feature trial. |
| Reproducible failure | Capture the first divergence, replay it on the host, change one cause and repeat the same workload. Preserve the failing case as a regression. |
| Intermittent success | Repeat unchanged boots or cycles appropriate to the fault. Publish the denominator and remaining uncertainty. |
| Correct counters but poor feel | Record the actual action and analyze timing across input and presentation. Check motion conservation before tuning pointer gain. |
| Missing operator action, overwritten startup log or unavailable peripheral | Credit only observed checks. Keep the combined result incomplete and retry the missing check. |
| Expected result and verified return | Retain the payload and evidence, update the exact capability and choose the next dependency. Recheck the integrated profile after merging changes. |

An expected refusal can pass a **refusal test**. It leaves the underlying
feature unqualified. Keep inventory, host replay, VM, native acceptance and
return integrity distinct. Multiple independent successes across releases
do not establish a combined working configuration.

## Examples worth repeating

- **Pro8,1** rehearsed [recovery without input](machines/macbookpro8-1.md#first-console-checkpoint)
  and isolated [one flip and restoration](machines/macbookpro8-1.md#december-14-native-single-flip-and-restoration)
  before asking the operator to use a full desktop.
- **Air7,2** exercised [integrated Home](machines/macbookair7-2-current.md#unified-home-on-air72)
  with a visible checklist and recorded unavailable peripherals separately.
- **Air6,1** preserved the previous lighting result after a
  [connected workload](machines/macbookair6-1.md#persistent-home-and-connected-workload)
  lost the radio startup marker. A good interactive session still left a
  specific combined check open.
- **Pro11,2** measured [cursor service during display waits](machines/macbookpro11-2.md#december-18-cursor-latency-investigation)
  and switched to bounded summaries for longer sessions.
