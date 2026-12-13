# Audio, camera and expansion driver references

Research snapshot, November 26, 2026. Device status comes from the
[computer and driver inventory](../hardware-driver-inventory.md). The references
below describe interfaces or observed upstream behavior. Exact codec routes,
firmware resources, sensor IDs and bridge topology still come from the unit.

## MacBookPro8,1 analog audio and Cirrus CS4206

The unit has Intel HDA `8086:1c20`, Cirrus CS4206 `1013:4206` and codec
subsystem `106b:1c00`. SrvrOS integrates this exact CS4206 route. The built-in right speaker
and teardown passed. The tested unit has a broken left speaker.
[Pro8,1 capability ledger](../machines/macbookpro8-1.md#capability-ledger) The boot-time probe in `audio.c`, the
command and stream mechanics in `hda_core.c`, and the pin/route validation in
`hda_codec.c` are the existing starting points. [Pro8,1 captured identity](https://github.com/PaulMDemers/SrvrOS/blob/d29e669f5/docs/machines/macbookpro8-1.md#identity-and-baseline) · [Controller binding](../../kernel/src/drivers/audio.c) · [HDA core](../../kernel/src/drivers/hda_core.c) · [CS4208 profiles](../../kernel/src/drivers/hda_codec.c)

| Primary reference | Where to start |
| --- | --- |
| [Intel HDA 1.0a](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf) | Chapters 3 and 4 cover capability/stream registers, codec reset and discovery, command/response paths and BDL DMA. Chapter 7 covers widget capabilities, pin defaults, connection lists, amplifier, GPIO, pin sense and unsolicited response verbs. |
| [Linux v6.12 Intel HDA controller](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/hda_intel.c) · [PCI ID definitions](https://github.com/torvalds/linux/blob/v6.12/include/linux/pci_ids.h) | Locate `HDA_CPT` in `azx_ids` and `PCI_DEVICE_ID_INTEL_HDA_CPT` (`0x1c20`) in the header. Then trace the PCH capabilities and buffer-position policy. |
| [Linux v6.12 Cirrus codec driver](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/patch_cirrus.c#L350-L375) | `cs420x_fixup_tbl` matches codec SSID `106b:1c00` to `CS420X_MBP81`. That [fixup](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/patch_cirrus.c#L507-L530) describes an internal-mic ADC2 coefficient and chains the `CS420X_GPIO_13` fixup. Trace `patch_cs420x` and `cs_automute` for codec parsing and amp GPIO policy. |
| [Linux HDA diagnostic notes](https://www.kernel.org/doc/html/v6.12/sound/hd-audio/notes.html) | The codec proc file, pin overrides and unsolicited-event sections explain how to compare firmware pin defaults with effective Linux routing. |

This review found public HDA protocol documentation and the exact Linux quirk.
A public Cirrus CS4206/CS4208 register manual was unavailable in the sources
reviewed. The public CS4207 manual describes a different part. Record the
controller class, PCI subsystem, revision, codec address, codec subsystem,
widget connection lists, effective Linux pin settings, GPIO/EAPD state and
physical jack wiring. The repo collector already saves `/proc/asound/card*/codec#*`.
[Cirrus product catalog](https://www.cirrus.com/product-category/codecs) · [CS4207 datasheet](https://statics.cirrus.com/pubs/proDatasheet/CS4207_F4.pdf) · [SrvrOS hardware collector](../../tools/capture_linux_hardware.py)

First qualify enumeration and read-only codec verbs, then a bounded low-volume
speaker tone and stop with DMA retired. Headphone insertion/removal and amp
muting need their own observations. Apple lists digital output on the Pro8,1
model's shared jack. If required, confirm the actual S/PDIF pin/converter path
and verify an external receiver lock separately. [Apple Pro8,1 product specification](https://support.apple.com/en-gb/112600)

## CS4208 route completion and microphone capture

The Air7,2, Air6,1 and Pro11,2 have CS4208 `1013:4208` playback. Their codec
subsystems are `106b:7e00`, `106b:7100` and `106b:5e00`, respectively. Track
speaker, headphone and microphone routes independently. On the Pro11,2 sound
branch, automatic headphone routing has matching diagnostic evidence. The
operator confirmed the later Sound controls and unplug-under-playback test,
while its log ends before the checklist actions. Repeat those actions on an
integrated release with start, route-transition and exit receipts.
[SrvrOS codec profiles](../../kernel/src/drivers/hda_codec.c) · [Air6,1 audio record](../macbookair6-1-audio.md) · [Pro11,2 sound branch](https://github.com/PaulMDemers/SrvrOS/blob/92226f94/docs/machines/macbookpro11-2.md)

- **Analog or digital microphone input.** Follow HDA 1.0a chapter 3 for input
  stream capabilities and DMA descriptor layout, chapter 4 for BDL and stream
  control, and chapter 7 for ADC conversion, connection selects, input pin
  control and gain. Upstream `patch_cs4208`, `patch_cs420x` and the generic
  input path parser document what the Linux reference chooses. Capture the
  selected ADC NID, input mux, rail or bias state, wiring, channels, supported
  format and input gain on the actual machine. [Intel HDA 1.0a](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf) · [Linux Cirrus codec driver](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/patch_cirrus.c) · [Linux generic HDA widget and input parser](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/hda_generic.c) · [Linux HDA stream layer](https://github.com/torvalds/linux/blob/v6.12/sound/hda/hdac_stream.c)
- **First capture checkpoint.** SrvrOS's current audio service and DMA path
  are oriented around playback. Qualify a single input-stream owner with
  bounded buffers, explicit stream tag and stop proof, using a generated test
  tone to confirm sample rate, level and channel assignment. Verify repeated
  open/stop and buffer retirement. Confirm headphone-jack microphone and any
  separate Mini line input only after capturing their routes. [SrvrOS audio service](../../kernel/src/drivers/audio.c) · [SrvrOS stream implementation](../../kernel/src/drivers/audio_stream.inc) · [Mac mini audio capabilities](https://support.apple.com/en-ca/111931)

## HDMI and DisplayPort audio

The Air6,1 has `8086:0a0c` with codec `8086:2807`; its SrvrOS HDA snapshots
show controller state only. The Pro11,2 has `8086:0d0c` with `8086:2807`.
The Air7,2 has branch-only display-HDA observations. Pro8,1 and planned
models need a read of the actual digital codec/connector route, including the
GPU selected by firmware on the Pro11,3. [Air6,1 display-HDA evidence](../macbookair6-1-display-ownership.md) · [Pro11,2 capture](../machines/macbookpro11-2.md) · [Air7,2 display branch](https://github.com/PaulMDemers/SrvrOS/blob/af822833/docs/machines/macbookair7-2-current.md)

- **Protocol and implementation references.** Intel HDA 1.0a §7.3.3.34–.39
  covers ELD reads, converter channel count and the packet buffer for sink
  audio metadata. Linux v6.12 maps `0x80862807` to `patch_i915_hsw_hdmi`.
  Follow the selected pin/converter, ELD reads, display power-domain/component
  binding and hotplug callback before enabling a stream. The GPU side and the
  HDA function share the link state. [Intel HDA 1.0a](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf) · [Linux HDMI/DP codec dispatch](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/patch_hdmi.c#L4314-L4327) · [Linux Intel display audio](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/i915/display/intel_audio.c)
- **Capture and first checkpoint.** Save the GPU and HDA PCI IDs, connector
  and PHY route, codec pin/converter graph, ELD validity, and supported audio
  modes for one known sink. Establish display ownership and read-only ELD
  correlation before stereo PCM. Follow with mute, disconnect, reconnect and
  controller stop, with the internal playback route still usable.
  [Display and power references](display-power.md)

## FaceTime HD PCIe camera

The Pro11,2 inventory confirms Broadcom PCIe `14e4:1570`. The primary
implementation reference is the out-of-tree reverse-engineered `facetimehd`
driver, pinned here at `4159eef064e4170cbd94fd6c633cbd04bf589c4d`. A vendor
register or firmware interface specification was unavailable in the sources
reviewed. Apple product descriptions list a camera's user-facing capabilities.
The PCI ID and subsystem determine which transport reference applies.
[Pro11,2 machine record](../machines/macbookpro11-2.md) · [Apple Retina 15-inch specifications](https://support.apple.com/en-us/111935) · [FacetimeHD upstream project](https://github.com/patjak/facetimehd/tree/4159eef064e4170cbd94fd6c633cbd04bf589c4d)

| Reference | What to inspect |
| --- | --- |
| [PCI binding and lifecycle](https://github.com/patjak/facetimehd/blob/4159eef064e4170cbd94fd6c633cbd04bf589c4d/fthd_drv.c) | `fthd_pci_id_table` binds `14e4:1570`. Follow BAR reservation, bus mastering, interrupt setup, `fthd_pci_probe` and removal. |
| [Hardware initialization](https://github.com/patjak/facetimehd/blob/4159eef064e4170cbd94fd6c633cbd04bf589c4d/fthd_hw.c) · [ISP protocol](https://github.com/patjak/facetimehd/blob/4159eef064e4170cbd94fd6c633cbd04bf589c4d/fthd_isp.c) | The sensor power path can involve ACPI `CMPE`. Trace the ISP boot, firmware startup, message rings, command completion, sensor identity and calibration selection. Verify `CMPE` and its resources on the unit before any invocation. |
| [Buffer mapping](https://github.com/patjak/facetimehd/blob/4159eef064e4170cbd94fd6c633cbd04bf589c4d/fthd_buffer.c) · [Capture lifecycle](https://github.com/patjak/facetimehd/blob/4159eef064e4170cbd94fd6c633cbd04bf589c4d/fthd_v4l2.c) | Follow buffer queue ownership, frame completion, stream stop and unwind. V4L2 is a Linux reference for testing and lifecycle, while the ISP protocol lives in the driver. |
| [Firmware extractor at `961774d`](https://github.com/patjak/facetimehd-firmware/blob/961774dc3bbcb77c5b1ed257b179fb37d0d9534e/Makefile) · [Apple 10.12.6 Combo Update](https://support.apple.com/en-ca/106425) | The extractor documents macOS 10.12.6 as its default source for firmware `5.60.0` and sensor set files, and 10.11.5 for older firmware `1.43.0`. The ISP requests `facetimehd/firmware.bin` separately from sensor set files. Record the package version, extraction revision, firmware hash and selected sensor profile. Firmware redistribution rights remain unverified. |

Capture PCI subsystem, BAR sizes, interrupt mode, firmware version/hash, ACPI
power resources, module revision, sensor ID and advertised format from a known
working reference boot. First qualify read-only PCI/resource identification and
refusal for a mismatched device. Then prove bounded firmware boot and stop
before opening a capture queue. Verify one mode produces fresh frames, the
camera indicator tracks capture, and stop retires buffers and the sensor power
claim. Keep raw camera images and unit details in local records. Existing
SrvrOS PCI and DMA-owning drivers are useful lifecycle precedents.
[SrvrOS PCI enumeration](../../kernel/src/arch/x86_64/pci.c) · [SrvrOS xHCI lifecycle](../../kernel/src/drivers/xhci.c) · [Linux capture-interface documentation](https://cdn.kernel.org/doc/html/latest/userspace-api/media/v4l/dev-capture.html)

## USB camera identification

On the Airs and Pro8,1 capture `lspci` and USB interface descriptors before
choosing a camera stack. The advertised FaceTime name can span transports.
If an interface is USB Video Class `0e`, use the reported `bcdUVC`, video
control and streaming descriptors, formats, alternate settings and endpoint
type to choose a path. For an isochronous endpoint verify that the specific
SrvrOS host controller can schedule it, including a transaction translator
if present. The first bounded test is a single declared mode with frame
boundaries, missing-packet handling, stop and re-open. Keep vendor-specific
firmware or initialization separate when the descriptors require it.
[USB-IF UVC 1.1](https://www.usb.org/document-library/video-class-v11-document-set) · [USB-IF UVC 1.5](https://www.usb.org/document-library/video-class-v15-document-set) · [Linux UVC descriptors and device matches](https://github.com/torvalds/linux/blob/v6.12/drivers/media/usb/uvc/uvc_driver.c) · [Linux UVC streaming](https://github.com/torvalds/linux/blob/v6.12/drivers/media/usb/uvc/uvc_video.c) · [SrvrOS USB references](usb-storage-input.md)

## Thunderbolt host interface and external ports

Apple lists Thunderbolt on the early 2011 Pro and 2015 Air, and Thunderbolt 2
on the Mid 2014 Retina and Late 2014 Mini. These product specifications are
inventory leads. The in-repo captures do not establish an accepted SrvrOS
Thunderbolt host interface. A direct Mini DisplayPort monitor follows the
GPU/connector path. Thunderbolt DisplayPort tunnels and PCIe device tunnels
require their own host-router and hotplug work. [Apple Thunderbolt developer guide](https://developer.apple.com/library/archive/documentation/HardwareDrivers/Conceptual/ThunderboltDevGuide/Introduction/Introduction.html) · [Early 2011 Pro](https://support.apple.com/en-gb/112600) · [Early 2015 Air](https://support.apple.com/en-tm/111956) · [Mid 2014 Retina Pro](https://support.apple.com/en-us/111935) · [Late 2014 Mini](https://support.apple.com/en-ca/111931)

| Primary reference | Where to start |
| --- | --- |
| [Linux v6.12 NHI driver](https://github.com/torvalds/linux/blob/v6.12/drivers/thunderbolt/nhi.c) · [Legacy controller IDs](https://github.com/torvalds/linux/blob/v6.12/include/linux/pci_ids.h) · [NHI registers](https://github.com/torvalds/linux/blob/v6.12/drivers/thunderbolt/nhi_regs.h) | Match PCI class, device ID and subsystem against `nhi_ids`. Some first- and second-generation bridges share IDs with the host interface. Trace `nhi_probe`, ring initialization and shutdown after confirming the function. |
| [Linux connection manager](https://github.com/torvalds/linux/blob/v6.12/drivers/thunderbolt/tb.c) · [Tunnel implementation](https://github.com/torvalds/linux/blob/v6.12/drivers/thunderbolt/tunnel.c) | `tb_scan_switch`, `tb_handle_hotplug` and the DP/PCIe tunnel allocators show route discovery and teardown. Read the connection-manager path selected for the device generation. |
| [Linux Thunderbolt administration](https://www.kernel.org/doc/html/v6.12/admin-guide/thunderbolt.html) · [Linux PCIe hotplug](https://github.com/torvalds/linux/blob/v6.12/drivers/pci/hotplug/pciehp_hpc.c) | Distinguish firmware and software connection managers, authorization, DMA protection and downstream PCI hotplug. The Linux document covers newer hardware too. Match legacy features against the actual host. |

Record PCI tree, NHI/BAR and bridge IDs and ownership, applicable ACPI methods,
link generation, supported tunnel topology and platform DMA protection. Collect
Ubuntu's controller and topology before and after attaching one known device.
First confirm the direct-display case if applicable and read-only NHI identity.
Then qualify one tunnel and repeatable hotplug with exact endpoint and DMA
retirement. PCIe tunneling depends on a working DMA admission/isolation model.
The existing SrvrOS PCI enumeration and Air VT-d observations give starting
points for those dependencies. [SrvrOS PCI code](../../kernel/src/arch/x86_64/pci.c) · [Display and power references](display-power.md)

## Additional ports to confirm on the unit

These leads come from product specifications. The project records do not
currently contain the exact controller identities or SrvrOS qualification.

| Device lead | Implementation references and first evidence |
| --- | --- |
| **Pro8,1 FireWire 800** | Capture the PCI OHCI controller ID, class and link topology. Use the [Linux FireWire subsystem guide](https://ieee1394.docs.kernel.org/en/latest/about.html) and [v6.12 OHCI driver](https://github.com/torvalds/linux/blob/v6.12/drivers/firewire/ohci.c) for bus reset, self-ID, async contexts and teardown. Start with local controller and self-ID evidence, with remote DMA permissions disabled. Verify the peripheral protocol separately if an actual workload needs it. [Apple 2011 Pro specifications](https://support.apple.com/en-gb/112600) |
| **Pro8,1 slot-loading SuperDrive** | Verify the drive is present and record its SATA port, ATA signature, ATAPI packet size and reported sector size. Follow `atapi_xlat` and packet completion in [Linux libata](https://github.com/torvalds/linux/blob/v6.12/drivers/ata/libata-scsi.c) and media state/read handling in [Linux SCSI optical driver](https://github.com/torvalds/linux/blob/v6.12/drivers/scsi/sr.c). Start with read-only identification and known-disc block reads, then media-change/eject and filesystem support if needed. [Apple 2011 Pro specifications](https://support.apple.com/en-gb/112600) · [SrvrOS AHCI](../../kernel/src/drivers/ahci.c) |
| **Macmini7,1 IR receiver** | Capture USB interface ID and report descriptor. If it matches `appleir_devices`, use the [Linux Apple IR driver](https://github.com/torvalds/linux/blob/v6.12/drivers/hid/hid-appleir.c) for remote timing, repeat and release. Verify one paired remote and absence of spurious keyboard input. [Apple Late 2014 Mini specifications](https://support.apple.com/en-ca/111931) |
