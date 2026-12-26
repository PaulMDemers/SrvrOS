// Separate same-boot profile. True selects the disposable VM only.
pub const vtd_pair = true;
pub const separate_observer = true;
// Disposable OVMF only.
const efi = @import("std").os.uefi;
pub const agents = @import("agents.zig");
pub const reportRefusal = @import("agent_hold.zig").reportRefusal;
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;
pub const provider_survey = true;
pub const panel_fixture = true;
fn survey() anyerror!efi.Status {
    @import("child.zig").trace("Distinct firmware observer verified\n");
    return @import("agent_relay_vector.zig").survey();
}
pub fn main() efi.Status {
    return @import("origin.zig").run(survey);
}
