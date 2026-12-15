# Desktop Wi-Fi connection lifecycle

This is the proposed contract for the desktop Wi-Fi paths. It starts with
one active network provider and the existing same-adapter recovery checks.
See the [MacBook Pro trial record](machines/macbookpro11-2.md#netgear-desktop-return-and-lifecycle-audit)
for the observations that motivate the change.

The [three-adapter regression](machines/macbookpro11-2.md#integrated-three-adapter-regression)
records two cases where the radio acknowledged Discover and the DHCP loop
reached its poll ceiling before receiving an Offer. The Request retry policy
below applies after an Offer has been accepted. A follow-up capture should
record AP/server visibility and the receive window for the same transaction.
The Edimax desktop resolver failure is tracked separately from DHCP.

## Identity and state

Track attachment, the discovered network, and the connection attempt separately.
An attachment gets a new instance ID when USB enumerates a replacement, even if
the device returns on the same port with the same xHCI slot and MAC. A scan
revision identifies the current network choices for that instance. Each
accepted Connect gets a new attempt ID. Commands and completions must match
the instance and the relevant scan revision or attempt. DHCP replies must
also match the live transaction and the expected DHCP peer.

| State or fact | Owner | Meaning in System |
| --- | --- | --- |
| USB presence | USB controller and hub | The attachment exists |
| Driver binding | Wi-Fi provider | The driver can service discovery and connection commands |
| Associating or authenticating | Station driver | WPA has yet to authorize data |
| Obtaining an IP address | Network configuration | WPA succeeded and address configuration is in progress |
| Connected | Network configuration and resident worker | WPA succeeded, a usable local configuration is installed, and the provider can exchange data |
| Reachability | Network diagnostics | Local gateway, DNS or HTTP checks have individual outcomes |
| Disconnecting or recovering | Connection owner | New Connect commands wait for cleanup |
| Disconnected, retry available | Connection owner | Cleanup is verified and System can start a fresh attempt |
| Device unavailable | USB or connection owner | The attachment is gone or ownership could not be retired safely |

An accepted command reports admission immediately. The eventual result carries
its attempt ID and failed stage, and stays visible until the next user action
or attachment change. Preserve the selected network after a recoverable
failure if the same attachment and current discovery still identify it.
Revalidate stale selections. Refresh should distinguish requesting a scan from
reading the current snapshot. Keep DNS and HTTP in diagnostics. A failed
reachability check leaves an otherwise usable local connection available.

## DHCP and Connect retry

Use elapsed monotonic time for the DHCP stage deadline and keep a separate
work limit to bound polling if the clock stalls. After accepting an Offer,
allow at most one Request retransmit within that deadline, after a
retransmission interval and only while the original provider remains current.
Require the first transfer and its buffers to be settled and the transaction
to still be awaiting an ACK. Reuse the DHCP transaction ID, offered address
and server selection. Send a new encrypted frame with a fresh packet number
and normal transfer identity. Stop further sends after a matching ACK, a NAK,
timeout or loss of the owning attachment. A radio ACK is transport evidence.
The DHCP server's ACK authorizes installing the lease.

The shared bounded DHCP loop measures its two-second window with the
monotonic clock, including while the native USB path masks timer interrupts.
It permits up to 64 polls per elapsed millisecond within the enclosing
probe's work budget and bounds clock checks if time stops advancing.
One Discover retry can use the same transaction ID after one second.

The Netgear desktop path permits one Request retry after 250 ms. The driver proves successful USB
completion of the original Request. An ACK that arrives after retry queue
admission can still cancel the queued frame before its USB submission. The
attempt log records queue admission separately from the retry's USB and
radio receipts. System publishes Connected after DHCP and worker handoff.
Network Utility runs Ping and DNS Lookup, and Terminal runs the HTTP check.

Keep local address acquisition failures distinct from USB faults or ownership
refusals. A fresh Connect after a timeout gets a new DHCP transaction.
Re-enable Connect only after the original network scope, callbacks, queues,
and station keys have retired as required by the driver. Reject late replies
and stale commands. Use bounded failure reporting for hardware faults and
preserve the existing quarantine behavior when retirement cannot be proved.

## Session-owned networking

A bounded connection reports `SRV_NET_LINK_CLIENT_ONLY` in the network
status flags through disconnect and reconnect. The service supervisor
leaves services that require networking pending. The kernel also refuses
TCP listeners on this path. An automatically started web server would keep
a listener alive through disconnect and prevent worker retirement. Ordinary
network startup retains its existing listener and supervision behavior.

## Disconnect and replacement

Block new submissions and invalidate the old commands before draining their
owners. Stop the network worker and complete or explicitly terminate the old
sockets. If the attachment remains usable, drain the transport, leave the AP,
erase keys and return the driver to a verified idle state. On removal, stop
using the old slot and prove endpoint retirement or Disable Slot before
releasing DMA references. Deconfigure the old IP state and release its
provider before selecting another. Keep attachment identity separate from
the selected default route.

## Qualification order

1. Exercise the native driver and service with a USB completion and radio
   ACK but no AP delivery, a Request that reaches the AP without a server
   ACK, a delayed valid ACK, and a late ACK after the deadline. Keep
   transport receipts, AP visibility, and DHCP acceptance separate.
2. Prove a connection with local IP data when external DNS or HTTP fails.
   Check stage reporting, retry eligibility, stale commands, and a fresh
   same-boot Connect after a failed attempt.
3. Prove orderly Disconnect with active sockets and USB storage, followed by
   same-adapter reconnect. Test AP and USB loss in each major stage and prove
   Netgear hub reattach before testing an adapter switch.
4. Compare SrvrOS and the ASUS captures in the cold test with all three
   adapters on the hub and four 32 KiB Netgear receives. Pair the evidence by
   attachment, attempt and transaction. Use both verified exit evidence and
   rolling snapshots from the matched release and session.
