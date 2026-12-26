// Disposable OVMF. Model the Pro devices and query actual EFI services.
const efi = @import("std").os.uefi;
const inner = @import("agent_cpu_provider_inner.zig");
pub const separate_observer = true;
pub const agents = inner.agents;
pub const reportRefusal = inner.reportRefusal;
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;
pub const provider_survey = true;
pub const panel_fixture = true;
pub const terminal_label = inner.terminal_label;
pub var measurement: []const u8 = "";

pub fn beforeLimine(bs: *efi.tables.BootServices, release: u64) !void {
    try inner.beforeLimine(bs, release);
    measurement = inner.measurement;
}
fn survey() anyerror!efi.Status {
    return @import("observer.zig").launch(@import("fixture.zig").Model);
}
pub fn main() efi.Status {
    return @import("origin.zig").run(survey);
}
