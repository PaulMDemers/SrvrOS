// Dedicated terminal qualification. Even a successful comparison comes
// back to the GRUB photo stop. Never give Limine control in this image.
const std = @import("std");
const efi = std.os.uefi;
const reader = @import("prelimine.zig");
pub const separate_observer = true;
pub const agents = @import("agents.zig");
pub const reportRefusal = @import("agent_hold.zig").reportRefusal;
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;
pub const provider_survey = true;

var report: [220]u8 = undefined;
pub var measurement: []const u8 = "";

pub fn beforeLimine(bs: *efi.tables.BootServices, release: u64) !void {
    const r = try reader.observe(bs);
    measurement = try std.fmt.bufPrint(&report, "PRO STOP VT-d EFI {x:0>16} x2 GSTS={x:0>8}\r\n" ++
        "TE={d} QIE={d} IRE={d} root={d} IRTA-base={d}\r\n" ++
        "Prior GSTS/root flag {s}. Table identity unknown. Loader stopped.", .{
        release,
        r.gsts,
        r.gsts >> 31,
        (r.gsts >> 26) & 1,
        (r.gsts >> 25) & 1,
        @intFromBool(r.root_present),
        @intFromBool(r.irta_present),
        if (r.historicalFieldsMatch()) "match" else "differ",
    });
}

fn survey() anyerror!efi.Status {
    const obs = @import("observer.zig");
    return obs.launch(obs.Native);
}
pub fn main() efi.Status {
    return @import("origin.zig").run(survey);
}
