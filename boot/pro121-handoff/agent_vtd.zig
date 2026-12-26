// Separate same-boot profile. True selects the disposable VM only.
pub const vtd_pair = false;
pub const separate_observer = true;
// This executable is embedded only in the Pro diagnostic launcher.
const efi = @import("std").os.uefi;
const observer = @import("observer.zig");
pub const agents = @import("agents.zig");
pub const reportRefusal = @import("agent_hold.zig").reportRefusal;
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;
pub const provider_survey = true;

fn survey() anyerror!efi.Status {
    return observer.launch(observer.Native);
}
pub fn main() efi.Status {
    return @import("origin.zig").run(survey);
}
