# Per-machine development records

For a new unit start with the [bringup standard](../device-bringup.md),
[Ubuntu setup](../ubuntu-device-agent-setup.md) and
[coordination guide](../agent-coordination.md). Check the
[compatibility matrix](../device-compatibility.md) for individual capabilities.
The records below own release-specific results and failures. Keep this index
short and put new trial details in the matching record.

Start [shared machine bringup](../unified-machine-bringup.md) with the
read-only Linux checks. The [single-image plan](../unified-machine-image.md)
describes how to qualify one shared desktop release across units.

## Native units

| Model | Record | Where to start |
| --- | --- | --- |
| MacBookPro8,1 | [Unit](macbookpro8-1.md) | Staged EHCI input, Sandy Bridge page flips and two lid cycles on the unified RAM desktop |
| MacBookAir7,2 | [Current](macbookair7-2-current.md) · [Journal](macbookair7-2.md) | Integrated Home, internal SSD browsing and opt-in writes, device retirement and recovery |
| MacBookAir6,1 | [Unit](macbookair6-1.md) | Persistent Home, connected workload and evidence across boots |
| MacBookPro11,2 | [Unit](macbookpro11-2.md) | Retina 2× Home, sustained input, CPU and graphics idle before dimming with core C7, lid suspend-to-idle and saved BCM4360 Wi-Fi with automatic reconnection |
| MacBookAir6,2 | [Unit](macbookair6-2.md) | Tear-free USB Home with continuous input, power monitoring, lighting and audio. Private BCM4360 passed DHCP and ping. Saved startup was simulated. SSD is opt-in and read-only. |
| MacBookAir7,1 | [Unit](macbookair7-1.md) | Saved Wi-Fi, lighting and trackpad timing |
| MacBookPro12,1 | [Unit](macbookpro12-1.md) | Offline 2× USB Home, trackpad gestures, seven hotkeys and [hardware double buffering](macbookpro12-1.md#2026-12-27--double-buffered-home) |
| MacBookPro11,3 | [Plan](macbookpro11-3.md) | Awaiting local inventory |
| Macmini7,1 | [Plan](macmini7-1.md) | Awaiting local inventory |

The [Apple Silicon build host](apple-silicon-build-host.md) uses the separate
[macOS guide](../macos-development.md) for x86_64 emulation.

## Maintaining a record

Use the [record template](TEMPLATE.md). Put portable observations, source
commits and acceptance summaries in Git. Keep raw inventories, images, local
mount paths, UUID/reboot state and full logs in the machine's ignored `build/`
records, with accepted recovery copies outside `build`. Do not commit secrets,
serial numbers or private documents. If there are multiple units of a model,
give each its own labeled record rather than overwriting another unit's evidence.

Before ending a work block or rebooting, record what is installed, what will run,
where evidence will be saved, whether reboot is armed, and what the next agent
turn should do. On return, collect first and clear stale planned/armed state only
after checking the host. Scripts do not provide cross-machine orchestration.

Updates to shared code should state the touched subsystem, base commit, tests,
physical evidence and remaining unknowns. Integrate through the shared branch's
owner/review process; other machines should record the new base and rerun relevant
regressions. An agent should not assume remote changes or another device's work
have landed until it fetches and inspects the actual commits.

## Historical references

The [previous index and detailed checkpoints](checkpoints-2026.md) preserve
earlier evidence. The [Air comparison](../air-profile-parity.md) and
[Apple expansion plan](../apple-hardware-expansion-plan.md) are dated snapshots.
