# Application lifecycle and document-owned dialogs

This is matched desktop protocol v16. Build the kernel, compositor and all GUI
clients together. The process budget is unchanged. One application may own many
document windows and their transient dialogs through one connection dispatcher.

## Modal dialog windows

`desk_window_open_dialog(connection, child, parent, title, width, height)` queues
an acknowledged window open. The parent must be live and admitted in the
same connection. Each parent supports one child. By default only a document
can own a dialog. Windows that opt in to `DESK_OPEN_WINDOW_STATE` also
allow that dialog to own one more dialog. The library propagates this flag
down the chain. A sibling document or unrelated application remains usable.
`OPEN.value` combines CONNECTION and MODAL; `OPEN.generation` identifies the
parent's window ID. The compositor validates that parent against the authenticated
PID. Unknown, closed, duplicate, over-depth and foreign parents are refused.

Activation of a blocked parent selects its deepest child and restores
the chain with each parent immediately below its child. Pointer, scroll
and context actions cannot reach a blocked parent. Dialog close restores its parent only if the dialog held focus;
it does not steal focus back from a different app. Parent lifetime cannot finish
before its children: the connection closes a child before sending its parent's
CLOSE and refuses parent disposal until child records are disposed.

`desk_dialog_window` is a caller-owned reusable presenter. Its `sync` function
never consumes events or blocks. Dispatch its child through the application's
single connection, draw the borrowed widget into that child's canvas and keep
storage until acknowledged retirement. A successful admission is not canvas
readiness: the merged PR160 correction keeps `sync` pending until CONFIGURE has
produced the first usable canvas. Keep the widget's previous layout while
pending; zero-sized relayout can lose its keyboard focus. Admission
refusal leaves an embedded fallback available; cancellation and allocation failure
preserve the document.
Titles update with the active view; dimensions are an initial admission request.
The presenter owns no filesystem jobs. Canceled chooser reads still drain through
their document's retained worker job before that owner can be freed.

Text uses this presenter for its unsaved/replacement prompts and Open/Save picker.
Preview uses the same presenter for its image picker. Close Window/Ctrl-W on a
dialog cancels that dialog, preserving the document or displayed image. Clipboard
requests use the focused dialog's identity; other document state stays separate.

## Close Window and Quit Application

Text's Ctrl-W/File → Close Window resolves only that document. Ctrl-Q/File → Quit
Text records application-wide intent through `desk_application_lifecycle` and
resolves one document at a time. A canceled prompt, canceled Save picker, or failed
save stops the remaining quit. Already closed documents stay closed. Accepted file
operations drain before window/job disposal. Closing the last document exits the
application and retires the shared file-worker pool.

Preview currently owns one image document, so Close Window and Quit Preview both
retire that application after its image/list workers drain and are reaped.
The shared `desk_file_job_retire` helper retains an idle worker PID across
nonblocking waits and refuses to retire accepted work while it is busy. The
compositor also uses it to collect its preferences worker before exit. The shared lifecycle
interface does not require applications to remain resident without windows.

Return to console requests cooperative closure of top-level documents. Existing
and newly admitted owned prompts stay interactive while their document resolves
Save/Discard/Cancel. A root admitted from an already in-flight launch receives
the same close request instead of a forced close. Cancel or a failed/canceled
save stops desktop exit; no decision is answered automatically. The emergency
Ctrl-Alt-Escape path remains separate and can discard unsaved edits.

## Open-document routing

Files in a persistent profile can resolve a document to a declared bundle
handler through **Open With** or a saved extension default. A bundle receives
the document path at launch. The built-in delivery path below remains the
fallback and handles explicit Text and Preview choices. [Application bundles](application-bundles.md)

For Files without a profile store, the launch worker collects matching
system editor extensions from validated manifests. A top-level Files
CONFIGURE packet carries this hint in `text` as a NUL-terminated list of
lowercase extensions separated and surrounded by spaces. Empty means no
extra handlers. Files uses the hint to offer **More apps…**. The desktop
worker validates the current bundles again for the chooser and at launch.
No profile preference is written in this session.

An admitted non-dialog Text/Preview window advertises OPEN_DOCUMENT service.
Only one Text window advertises for each application. A file-opening LAUNCH may
then be delivered to that existing process instead of spawning another instance.
An explicit launcher/new-app action continues to start a separate process.

Paths are absolute, at most 160 bytes including NUL, assembled into an owned
request buffer. Chunks carry a monotonic server request ID and exact offsets.
Malformed, stale and overlapping requests cannot replace an accepted intent.
Text copies the path into a new independent document record; Preview accepts it
only when its existing picker/image/file jobs are idle. A refused request can
fall back to another app instance. Acknowledgements retry transport pressure.
Acceptance means the app owns the request, not that file I/O succeeded; normal
application errors preserve existing documents/images.

The compositor bounds one outstanding request per service window. Queue pressure
can select a new instance before delivery. An unacknowledged timeout reports
uncertainty and disables that service registration rather than blindly replaying
an open that might already have succeeded. App/window death removes registration. Desktop exit declines new launches;
a refused delivery cannot reopen an app behind a pending desktop shutdown.
No generic external-app portal, filesystem permission boundary, arbitrary dialog
depth or stable external ABI is promised by these APIs.

## Validation

Host connection tests cover same-owner admission, depth limits, duplicate and
foreign parent refusal, child-before-parent retirement/disposal, sequential
quit cancellation, path ownership/offset checks, stale rejection and acknowledgement retry. Kernel
GUI tests reject client-forged open-document delivery. The actual Text/Preview
and lifecycle VM fixtures check consumers and saved data; the machine record owns
physical acceptance of a specific payload.

The compositor session fixture separately checks the routing authority: a
maximum-length path split across a wrapped queue, copied request ownership,
wrong PID/window/cookie and duplicate replies, explicit refusal fallback,
malformed sender fragments, queue headroom and request-ID exhaustion. Timeout
and owner retirement report uncertainty without replay; replies during close or
desktop exit cannot resurrect an application. These are host protocol checks,
not physical input or timing acceptance. Run them with `make test-desktop`.

The `--pointer` lifecycle fixture holds and releases real QMP mouse presses on
Save/Discard/Cancel and Text/Preview picker buttons, then checks exact saved
bytes and process retirement. Dialog and picker configuration is idempotent for
an unchanged effective layout, preserving capture between press and release.
Actual resize, disabling, loading/listing changes and focus loss still cancel it.
Keyboard-only lifecycle checks do not accept the pointer path.

The `--shutdown` fixture selects the actual Return to console menu item with an
unsaved document. It checks that the modal remains stable, Cancel retains edits,
canceling the Save picker returns to an editable desktop, Save writes exact bytes
before ordinary exit, and a pre-existing modal survives exit until Discard. It
reopens the desktop and requires the final process baseline and clean allocation.

Run the focused actual-consumer gates serially:

```sh
tools/host-env.sh python3 tools/desktop_text_windows_smoke.py
tools/host-env.sh python3 tools/desktop_preview_smoke.py
tools/host-env.sh python3 tools/desktop_lifecycle_smoke.py
tools/host-env.sh python3 tools/desktop_lifecycle_smoke.py --pointer
tools/host-env.sh python3 tools/desktop_lifecycle_smoke.py --shutdown
tools/host-env.sh python3 tools/desktop_lifecycle_smoke.py --crash
tools/host-env.sh python3 tools/desktop_lifecycle_smoke.py --refuse-dialogs
```

The crash case kills Preview with its owned picker live, then uses healthy apps
to save exact contents. The refusal case deliberately rejects modal admission
without exhausting general memory, then verifies embedded save/cancel/quit
recovery. Each fixture compares saved bytes and returns to the process baseline;
emergency/crash orphans are given a bounded init-reaper interval. Raw serial output is
preserved even when compositor/client writes interleave.

## Attended hardware trial

The explicit Air7,2 `--desktop-lifecycle-trial` stage profile (v75) uses the
ordinary combined battery/services session and opens Help's **Application
lifecycle trial** topic automatically. It has no deadline or automatic reboot.
The guide starts with a focused Open With checklist: default/explicit handler,
click/keyboard cancellation, unsaved sibling retention and Preview reopening.
Its older full checklist remains optional for that focused round and covers
parent/dialog focus, independent sibling input,
Close versus Quit, cancellation, saving, independent Files windows/history and
owned mutation prompts, Terminal shell/control/close cancellation, Files routing,
Preview retention,
screenshots, app/file I/O and input during the separate two-minute
`playwav /fat/share/examples/workload.wav` sample, and unsaved-work cancellation
during normal exit/reopen before returning to Ubuntu. Settings Test sound is
only a short tone; the original six-second `stereo.wav` remains the channel check.
Settings Stop cancels long playback; the command can be rerun for more time. Reopening with
`desktop battery` uses the ordinary session, without relaunching the checklist.
It does not increase process capacity or change another machine's profile.

After building matched normal/native/VM battery images, prepare an exact stage
using this machine's own compact workspace UUID:

The stage command copies prebuilt artifacts; it does not rebuild the native
kernel. `make all` alone updates only the ordinary kernel. Relink both explicit
battery kernels after a kernel dependency changes before recording a new stage.

```sh
tools/host-env.sh make -j2 all acpi-battery-kernel acpi-battery-vm-kernel
python3 tools/hardware_boot.py stage --desktop-volume YOUR_UUID \
  --desktop-battery --desktop-services --desktop-lifecycle-trial
tools/host-env.sh python3 tools/battery_home_desktop_smoke.py \
  --boot-session --services --audio --lifecycle-guide --workload-audio \
  --case profile-refusal --stage RELEASE
```

The exact-stage Q35 rehearsal verifies instruction delivery, application work,
normal exit/reopen and clean retirement. `--workload-audio` also runs the full
two-minute sample, saves a separate document while it plays and cycles Calculator;
exact playback bytes, duration and saved contents are checked. Its native battery profile correctly
refuses Q35; this is not native battery or physical dialog acceptance. Follow
the device-agent setup guide for install, recovery, run record and one-shot boot.
Do not install or reboot merely because staging completed.

The [Air7,2 physical record](machines/macbookair7-2.md#desktop-modal-and-unsaved-exit-retest-accepted)
accepts the reported modal-control and unsaved desktop-exit corrections on release
`1d1d5edce03523db`, following a successful user retest, clean exit/retirement and
prior-file preservation. Native playback has zero recorded underruns and a
released owner, but ended canceled; full two-minute completion remains VM
validation. This is bounded acceptance of that payload, not a general latency or
endurance guarantee.

The subsequent shared-runtime release `986d6c68fa19ba18` (PR172 integration
`aa93109`, including PR174 admission) accepts reported concurrent application use,
observed Text save and Preview image loading/close with clean retirement and
preserved prior files on Air7,2. No PCM playback ran in that native session;
explicit command parity and unreported checklist decisions are not promoted from
VM results. See the [current Air record](machines/macbookair7-2.md) for the exact
session, filesystem checks and acceptance limits.

## Launch, memory and redraw service windows

Process image loading, record clearing, fork cloning, mapping changes, mapping
refresh and address-space retirement now use the existing CPU0 serialization
owner to provide service windows between completed page batches. Unsafe process
and filesystem entries and same-process siblings remain gated. Removed frames
leave the live tracking prefix before a window; process slots remain reserved
until initialization or retirement finishes. Byte/frame bounds, poisoning and
failure/refusal behavior remain in force.

A separate checked exec prelude can copy a background child's image from a
completed read-only memory exFAT mount while another process owns storage.
The current namespace, executable permission, file identity, contiguous full
ValidDataLength and byte/cluster bounds must all qualify. It runs the same ELF,
stack, TLS and vector validation and the same allocation-failure cleanup. It
accepts only default console/closed standard descriptors and no file actions,
replacement, foreground changes or explicit user scope. The prepared main tuple
is published with READY and consumed once by a checked entry transition; ordinary
scheduler bind/clear still refuse a foreign owner.

Independent exit requires a quiet detached background continuation, the matching
current image, audited safe siblings or
siblings explicitly parked in the ordinary I/O admission wait,
verified tracked PTEs, only console/closed descriptors, no stream/network/audio/
surface/display ownership and no owned user scope. Worker retirement separately
checks and unmaps its exact TLS ownership. IRQs stay masked through final image
cleanup, runtime release and reap publication, preserving the foreign owner.
An unexpected checked unmap failure retains its frame and fail-stops. All
refusals use ordinary admission and original flushing/rights/cleanup. The 4,096
mapping bound applies only to the atomic attempt; larger images retain the
original loader/mapping limits and service windows. Stress deadlines and storage
integrity/durability rules are unchanged. Native acceptance is recorded per unit.
The explicit [launch/fcntl gate diagnostic](launch-gate-trace.md) records coverage
and first refusal reasons without changing these predicates or limits.

Periodic workspace captures keep their declared ten-second interval anchored to
capture start, so write completion latency does not accumulate between captures.
A write that overruns the period skips missed periods and arms a full next period;
there is no queued catch-up. The 64 KiB tail and rotation/checkpoint caps remain
unchanged, and missing startup/retirement evidence still fails qualification.

Graphics output and surface transfers keep their private copy allocation under
that owner until it is freed, and restore the scheduler-recorded address space
before a checkpoint. Surface initialization keeps its existing quota reservation
and retirement-epoch publication check across bounded fill batches. A foreign
owner or early boot keeps the previous synchronous fallback; these changes do
not authorize an unsafe continuation to join someone else's mutable operation.
No audio driver, buffer policy, EC deadline or native model gate changes here.

`latency reset`, then `latency off` after a workload, reports whole process
operation spans separately from sampled critical sections and timer/input gaps.
`entry_if_off` counts entry state, not uninterrupted masked duration; operation
spans include scheduling. The automatic `tools/desktop_app_latency_smoke.py`
fixture cycles actual Calculator/Files/Text/Preview clients without audio,
resizes them, verifies the retained document's exact bytes and process baseline,
and saves raw metrics. Its host wall timings include QMP typing/shortcut delays
and must not be presented as app-only startup/close times. VM scheduling results
are diagnostics, not physical latency or audio acceptance.

The optional `--playback --rounds 1` fixture runs four actual app cycles during a
20-second stream using the existing player/HDA and checks the captured waveform,
underrun report, saved document and process baseline. Playback mode supports up
to four rounds (80 seconds); a missing completion report remains incomplete.
It changes test inputs, not audio implementation or physical acceptance.

The separate PR160 compositor worker owns asynchronous lifecycle/cache changes.
Consume this matched v15 baseline before combining them. The serialization owner
continues to exclude same-PID siblings during mutable memory operations; a worker
can move gate waits off the UI loop without making all of its memory work safely
concurrent with that loop. Kernel service availability, application-only startup
time, event-loop responsiveness and native audio acceptance are distinct checks.

## Directory metadata during foreign storage commits

Public dispatch invokes the callback-free READ_INFO prelude before acquiring
namespace ownership. A refused proof retains the complete original owned span
through fresh cancellation, user-mapping and FD checks, enumeration and copy.
Other directory operations retain that span. The previous PR498 native run had
zero handled entries because the wrapper acquired ownership first; it remains
failed feature evidence. The public-dispatch regression compiles the actual
helpers/wrapper together and fails against that old wrapper. Positive loaded-VM
and native admission counts are required before accepting the corrected route. VFS publication depth spans metadata/retire callbacks and
rollback; node publication and system namespace changes are excluded. The
existing scheduler proof rejects foreign-owner image aliases, unsafe sibling
continuations and wrong roots. Shared directory cursors and stale/retired node
bindings retain ordinary gate admission. No cached listing replaces live size,
mtime, inode or open-content size observations; the batch maximum stays 16.

Refusal changes neither cookie nor output, then regains the original I/O gate,
checks cancellation, revalidates user mappings and resolves the descriptor
again. The user copy stays in the same interrupt-excluded snapshot. READ, PATH
and CHDIR retain their original entry gate. A compact directory-admission row
records handled/entry and refusal counts in existing sync checkpoints, including
final logs. This is diagnostic evidence, not a substitute for the original
500 ms loop, ten-second whole-app and complete workload/retirement checks.
