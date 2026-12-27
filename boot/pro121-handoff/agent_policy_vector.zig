// Disposable OVMF only. Verify the live firmware census and a known PI
// provider before testing the synthetic policy result or drift path.
const efi = @import("std").os.uefi;
const inner = @import("agent_policy.zig");
pub const panel_fixture = true;
pub const separate_observer = true;
pub const agents = inner.agents;
pub const reportRefusal = inner.reportRefusal;
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;
pub const provider_survey = true;
pub const terminal_label = inner.terminal_label;
pub const beforeLimine = inner.beforeLimine;
pub const main = inner.main;
pub var policy_controller: ?efi.Handle = null;
pub var measurement: []const u8 = "";

pub fn guest(bs: *efi.tables.BootServices, step: *[]const u8) !u2 {
    var text: [220]u8 = undefined;
    _ = policy_controller orelse return error.NoController;
    _ = try @import("cpu_provider.zig").report(bs, true, 1, step, &text);
    step.* = "policy comparison";
    return @import("pci_policy.zig").selector(0, if (@import("profile").drift) 4 else 0);
}
