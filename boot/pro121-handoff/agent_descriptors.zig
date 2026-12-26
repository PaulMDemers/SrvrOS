// Independent attended measurement. The observer unloads the child and
// returns a bounded PRO STOP message on success as well as refusal.
const efi = @import("std").os.uefi;
const observer = @import("observer.zig");
const terminal = @import("legacy_descriptors.zig");
const simulated = @hasDecl(@import("root"), "panel_fixture");

pub const separate_observer = true;
pub const agents = @import("agents.zig");
pub const reportRefusal = @import("agent_hold.zig").reportRefusal;
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;
pub const provider_survey = true;
pub const terminal_label = "09m  VT-d maps";

// Keep both complete EFI maps and sorting scratch in the loaded image.
// Zig's PE writer otherwise emits over 2 MiB of unused initial file data.
// Size follows the type, and the loader reserves the section before entry.
const bytes = @sizeOf(terminal.Bracket);
const alignment = @alignOf(terminal.Bracket);
comptime {
    asm (@import("std").fmt.comptimePrint(
            \\.section .vtbuf,"bw"
            \\.balign {d}
            \\.globl pro121_vtbuf
            \\pro121_vtbuf:
            \\.space {d}
            \\.text
        , .{ alignment, bytes }));
}
extern var pro121_vtbuf: [bytes]u8 align(alignment);
const storage: *terminal.Bracket = @ptrCast(&pro121_vtbuf);
var report: [220]u8 = undefined;
pub var measurement: []const u8 = "";

pub fn beforeLimine(bs: *efi.tables.BootServices, release: u64) !void {
    @import("root").measurement = "";
    storage.count = 0;
    defer storage.clear();
    const step = &agents.routes.step;
    if (simulated) {
        step.* = "guest map service";
        try @import("root").guestMaps(bs, storage);
    }
    const sample = if (simulated)
        try @import("legacy_integration_sim.zig").mappedSample(@import("profile").scenario, step, storage)
    else
        try @import("legacy_prelimine.zig").nativeMapped(bs, step, storage);
    step.* = "descriptor comparison";
    const result = try storage.classify(sample);
    step.* = "descriptor report";
    @import("root").measurement = try terminal.describe(result, release, &report);
}

fn survey() anyerror!efi.Status {
    return observer.launch(if (simulated) @import("fixture.zig").Model else observer.Native);
}
pub fn main() efi.Status {
    return @import("origin.zig").run(survey);
}
