# Working across device agents

Each Ubuntu Mac has a local agent, checkout, recovery installation and exFAT
workspace. `main` is the shared integration baseline. This guide describes how
to contribute to one OS without turning device branches into separate OS forks.
Read it with [AGENTS.md](../AGENTS.md), the [Ubuntu setup guide](ubuntu-device-agent-setup.md)
and the [machine records](machines/README.md).

## Start a work block

1. Read the actual model/unit record and its local checkpoint. Check Git status,
   branch, source commit, installed boot state and any uncollected run. Preserve
   existing work; collect an outstanding physical run before staging another.
2. Fetch `origin` and inspect `origin/main` and relevant open pull requests.
   Fetching does not update the checkout. Record the base actually used; never
   assume a remote fix is present because a chat or document mentions it.
3. Put the bounded objective, subsystem/files, dependencies and next checkpoint
   in your own machine record before shared implementation. Publish that record
   with the work branch; use a draft PR when a shared-code change is underway.
   Check other records/PRs for overlapping work first.
4. Build and test one candidate at a time in a checkout. Hardware/VM scripts use
   shared paths and `latest` pointers. Independent hardware can work concurrently;
   simultaneous builds, staging or VM harnesses in one checkout cannot.

Use `device/<model>/<topic>` branches, with a unit suffix when needed. Each
agent edits its own unit record. A record is a coordination notice, not a lock:
if two unpublished changes overlap, Git cannot prevent duplicate work. Resolve
the overlap before integrating. Do not overwrite another agent's ownership or
claim another physical machine's validation.

For the shared kernel scanout handoff, use the original zero-initialized object
and preserve its provider/context through close. Do not copy an ownership object
to snapshot it; copy only its snapshot data. Close first stops reservations and
drains existing leases before provider validation, and failure keeps exclusion
pinned. The [handoff lifetime contract](intel-handoff.md#software-handoff-lifetime)
and actual-core regression cases cover these rules. They grant no native interval
or hardware assurances; each device still needs its own ownership evidence.

## Ownership and overlapping changes

The local device agent owns inventory, profile evidence, recovery, trials and
acceptance on that unit. The integration role owns review of shared contracts
and the order in which changes land; this can be the reference Air agent or a
user-designated reviewer. That role does not grant control of another machine.

For overlapping work, designate one implementation branch for the shared fix.
Other agents can produce sanitized descriptors, a reproducer, host fixtures or
results against that candidate. Keep unrelated device work moving. If no owner
has been agreed, prepare the reproduction and a small proposed change, mark the
conflict in its PR/record and defer conflicting integration. Do not silently
merge two competing implementations or force-push another agent's branch.

Current scopes come from each unit record and the actual open PRs, not a fixed
assignment in this guide. Air7,2 desktop work and Air6,1 power/idle work have
independent evidence. New agents start with their own inventory and basic
console/display/input/workspace acceptance. Check active subsystem changes before
duplicating them. The [archived handoffs](agent-handoffs-2026.md) describe earlier assignments.

Git branches, machine records and PRs are the durable coordination surface.
Reading another task is not authorization to message it or schedule agents.
Use cross-task messaging only with direct user authorization; otherwise publish
reviewable repository work and surface an unresolved ownership conflict locally.
No background agent scheduler or automatic reboot permission is implied here.

For supported trials, prefer the [manifest-driven workflow](device-workflow.md)
over copying checkpoint scripts. Its pending run must be collected and reviewed
before creating another. Keep current status concise and link dated evidence;
do not duplicate a long acceptance paragraph across several current guides.

## Share mechanisms; isolate hardware evidence

- Separate protocol/controller mechanics from model matching, report layouts,
  codec routing and quirks. Put shared controls in the widget library and shared
  window/input policy in the compositor, rather than copying them into apps.
- Add a device profile only from its captured IDs, descriptors and resources.
  A common enclosure or CPU family is not evidence of matching firmware, GPIO,
  audio routes, storage or EC registers. Unsupported hardware remains unavailable.
- Keep generic fixes and device enablement in separate commits where practical.
  A generic fix needs regression coverage for existing behavior; a new profile
  needs positive matching and negative/refusal cases. Do not make every sibling
  pass by widening a gate around one machine's constants.
- Keep blocking I/O out of input/render loops. Hardware operations need bounded
  waits, explicit worker/IRQ/queue ownership, cancellation and safe teardown.
  A timeout must not free memory or reuse DMA state still owned by hardware.
- Evolve shared structs, syscalls and wire formats deliberately: update all
  callers and tests together, document compatibility, and boot a matched kernel
  and userspace image. Do not copy a single binary from another release into an
  accepted payload and keep calling it the same release.
- Keep battery/AC readout, CPU policy, fan control, suspend/resume and GPU switching
  separate milestones. The Q35 full-uACPI fixtures do not authorize native EC/SCI
  activation. Ordinary desktop startup continues to omit optional AML probing.

## Integrate and consume changes

Publish coherent commits and a PR against `main`. Include the problem and
reproduction, affected profiles/contracts, exact tested source, host/VM results,
physical release/session if applicable, remaining unknowns and dependencies on
other PRs. Do not attach raw firmware, machine serials, credentials or private
USB files. Summarize sanitized evidence and retain the full local artifacts.

The integration owner reviews the diff and relevant CI before merging. Resolve
conflicts with the affected implementation owner; rerun tests when the merge
changes behavior. Keep `main` bootable. A passing CI job does not promote all
machines' capability ledgers to accepted. If a regression lands, revert or fix
the shared change with its evidence rather than hide it behind an undocumented
per-machine patch.

After a dependency lands, fetch and merge the actual `origin/main` into a clean
device branch, preserving local commits. Avoid rewriting published history or
reapplying a change already merged upstream. Record the new base, rebuild matched
artifacts and rerun affected host/VM checks before staging. Schedule the relevant
physical checks on that machine under its existing authorization. Acceptance of
an older release stays historical evidence, not a blanket pass for the new tree.

## CI cadence

The user disabled repository Actions on October 20 to avoid further hosted
minute consumption. Validate PRs locally and record exact source, commands and
results before merging; do not re-enable or dispatch Actions. The workflow below
remains a reference for local coverage if the repository setting stays disabled.


If Actions are enabled in future, the workflow is configured for pull requests
targeting `main`, pushes to `main`, and manual dispatch. Ordinary device-branch
pushes would not also run a second copy. Documentation-only diffs (`docs/**` and
Markdown files) would skip the full baseline; run `make check-docs` locally.
Pull-request path filtering considers the full PR diff: a docs-only follow-up
to an open code PR could still start a new baseline. Batch acceptance notes
before validation, or publish them as a separate docs-only change after the
validated code lands. A newer revision would cancel obsolete runs for the same
PR or branch. Keep a PR draft while its scope is being formed; with Actions
enabled, updating an open draft can trigger relevant PR validation.
Batch coherent changes rather than pushing every intermediate edit. CI evidence
must name the tested code revision; a docs-only follow-up does not claim a new
full CI run. If required status checks are added later, reconsider path filtering
so a skipped workflow cannot leave a required check waiting indefinitely.

The configured job has a 40-minute overall timeout. Its present expanded set of
VM scenarios has not been verified on a hosted runner under that limit; job
cancellation or an earlier failed step leaves later scenarios untested. The last
hosted success was on October 20, 2026 at `a19ce5c5`, before the current isolated
filesystem scenarios were added. The later non-cancelled run at `09207b0c` failed
the battery USB progress proof, rather than timing out. Treat these as evidence for
their revisions only; neither establishes a current CI pass or adequate timeout.

## Evidence and checkpoints

Use distinct states: planned, inventory captured, implemented, host-tested,
VM-tested, physically accepted for named checks, failed, and not tested. Give
source/release identities and limits. A general positive user report accepts
what was actually exercised; it does not silently close unmentioned gestures,
audio routes, power readings or failure paths.

Before every physical boot, save an ignored local run record containing:

- model/unit, branch/source and dirty state; exact stage manifest and hashes;
- workspace UUID/mount, current/previous releases and independent recovery copy;
- exact-stage VM receipts, known failures, intended checks and acceptance criteria;
- prior session/screenshot names, evidence destination and reboot authorization;
- reboot state: prepared, installed, armed, returned, collected or failed.

Before ending a work block, add its current objective, commits/PR, test results,
known issues, running processes, the next concrete command and what must not be
repeated. A checkpoint belongs in ignored local storage for volatile state, plus
a concise portable summary in the unit record. Accepted recovery and required
evidence must have copies outside `build` before `make distclean`.

On return, verify the actual host/boot state and collect the matching new session
before another install. Copy screenshots separately and verify hashes. Missing
completion markers and halts are incomplete/failed evidence. Keep failed attempts;
do not overwrite them with a passing retry. Serial writers can interleave, so
inspect process/result evidence before diagnosing a timeout as a kernel hang.
Do not weaken a completion predicate merely to get a green run.

## First handoff for a new machine

Follow the [bringup standard](device-bringup.md) and
[setup prompt](ubuntu-device-agent-setup.md#9-agent-handoff-and-integration-contract).
Start a [unit record](machines/TEMPLATE.md) with the observed identity, integration
base and one testable question. Put subsequent trial results in that record.
Keep this guide focused on coordination across machines.

## Archived handoffs

[Battery, storage, networking, runtime and display handoffs through December 2026](agent-handoffs-2026.md)
retain earlier scope, dependencies and trial outcomes.

### October 20 battery baseline handoff

The [original battery baseline](agent-handoffs-2026.md#october-20-battery-baseline-handoff)
documents the initial shared interface.
