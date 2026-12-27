// Terminal measurement. Never start the loader or invoke a policy method.
const efi = @import("std").os.uefi;
const observer = @import("observer.zig");
pub const separate_observer = true;
pub const agents = @import("agents.zig");
pub const reportRefusal = @import("agent_hold.zig").reportRefusal;
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;
pub const provider_survey = true;
pub const terminal_label = "09f  PCI exit policy";
pub var policy_controller: ?efi.Handle = null;
pub var measurement: []const u8 = "";
var report: [220]u8 = undefined;

pub fn beforeLimine(bs: *efi.tables.BootServices, release: u64) !void {
    const policy = @import("pci_policy.zig");
    const step = &agents.routes.step;
    const selector = if (@hasDecl(@import("root"), "panel_fixture"))
        try @import("root").guest(bs, step)
    else
        try policy.observe(bs, policy_controller orelse return error.NoController, step);
    @import("root").measurement = try policy.describe(release, selector, &report);
}

fn survey() anyerror!efi.Status {
    return observer.launch(if (@hasDecl(@import("root"), "panel_fixture")) @import("fixture.zig").Model else observer.Native);
}
pub fn main() efi.Status {
    return @import("origin.zig").run(survey);
}
