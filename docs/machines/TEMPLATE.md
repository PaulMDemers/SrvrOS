# MODEL — UNIT development record

Updated DATE. Summarize the current usable profile, last verified release
and main limitation in two sentences. Follow the [bringup standard](../device-bringup.md)
and [coordination guide](../agent-coordination.md).

## Identity and ownership

- Model, unit label, board, year, configuration and firmware
- Ubuntu kernel, boot arrangement, CPU, memory and display route
- Storage topology, replacements, PCI/USB IDs, input descriptors and audio codecs
- Sanitized inventory reference, missing reads and uncertain matches

## Current experiment

- Branch, integration base, matched pins, PR and shared ownership
- Stage, one question, changed subsystem and dependencies
- Working fallback and scope excluded from this trial
- Expected observation, abort condition, evidence locations and next step

## Capability ledger

Split rows when routes or profiles have different results. Distinguish
untested, host, VM, native partial, accepted for named checks, failed,
blocked and inapplicable. Link each result to its exact source and release.

| Capability | State | Evidence and configuration | Remaining check |
| --- | --- | --- | --- |
| Console and recovery without input | Untested | — | — |
| Keyboard | Untested | — | — |
| Pointer, buttons and gestures | Untested | — | — |
| Workspace and preserved files | Untested | — | — |
| Desktop, scale and apps | Untested | — | — |
| Input and display latency | Untested | — | — |
| Sound and routes | Untested | — | — |
| Panel and keyboard lighting | Untested | — | — |
| Temperature, fan and idle/load behavior | Untested | — | — |
| Battery and AC | Untested | — | — |
| Wired networking | Untested | — | — |
| Wireless networking | Untested | — | — |
| Presentation and restoration | Untested | — | — |
| Repeated sleep, wake and exit | Untested | — | — |
| Persistent Home and account separation | Untested | — | — |
| Combined workload and clean shutdown | Untested | — | — |

## Local handoff

Keep the [run record](../agent-coordination.md#evidence-and-checkpoints)
local. Record the boot ID, authorization, workspace, recovery, exact manifest,
prior sessions, expected changes and collection path there. Keep credentials,
serials, raw captures and private paths out of Git.

## Dated results

### DATE — question

- Source, release, profile and sanitized session reference
- Host checks and exact-stage VM results, separately
- Physical actions, operator report, observations and missed checks
- [Timing](../device-latency.md) when interactive, including workload, sample
  coverage, queue and presentation intervals, exceptions and comparison
- Restoration, exit, prior files, filesystem integrity and actual recovery
- Accepted scope, first failure or missing evidence, fallback and next question
