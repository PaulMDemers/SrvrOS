// OVMF-only failure path. The native relay has no injection flag.
pub const simulate_gop_drift = true;
// Disposable OVMF only. Same invocation checks as the native GRUB relay.
const relay = @import("agent_relay.zig");
pub const agents = relay.agents;
pub const provider_survey = true;
pub const hold_failure = true;
pub const grub_report = true;
pub const reportRefusal = relay.reportRefusal;

pub fn main() @import("std").os.uefi.Status {
    return relay.dispatch(@import("vector.zig").main);
}
