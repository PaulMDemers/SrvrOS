// OVMF-only failure path. The native relay has no injection flag.
pub const simulate_gop_drift = true;

const relay = @import("agent_relay.zig");
pub const agents = relay.agents;
pub const provider_survey = true;
pub const hold_failure = true;
pub const grub_report = true;
pub const reportRefusal = relay.reportRefusal;

pub fn main() @import("std").os.uefi.Status {
    return relay.dispatch(survey);
}

// Unlike the generic success fixture, preserve the injected error for GRUB.
fn survey() @import("std").os.uefi.Status {
    const obs = @import("observer.zig");
    return obs.launch(@import("fixture.zig").Model) catch |err| reportRefusal(err);
}
