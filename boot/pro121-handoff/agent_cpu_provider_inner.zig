// Attended terminal survey. No CPU I/O method types or VT-d adapter.
const efi = @import("std").os.uefi;
pub const separate_observer = true;
pub const agents = @import("agents.zig");
pub const reportRefusal = @import("agent_hold.zig").reportRefusal;
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;
pub const provider_survey = true;
pub const terminal_label = "09p  CPU I/O provider";

var report: [220]u8 = undefined;
pub var measurement: []const u8 = "";

pub fn beforeLimine(bs: *efi.tables.BootServices, release: u64) !void {
    measurement = try @import("cpu_provider.zig").report(bs, @hasDecl(@import("root"), "panel_fixture"), release, &agents.routes.step, &report);
}

fn survey() anyerror!efi.Status {
    const obs = @import("observer.zig");
    return obs.launch(obs.Native);
}
pub fn main() efi.Status {
    return @import("origin.zig").run(survey);
}
