pub const agents = @import("agents.zig");
pub const main = @import("observer.zig").main;

// The observer has already unwound. No firmware variables, files, mode
// changes or calls into the GOP under test. The existing GRUB path returns.
const std = @import("std");
const efi = std.os.uefi;
pub fn reportRefusal(err: anyerror) void {
    const con = efi.system_table.con_out orelse return;
    const bs = efi.system_table.boot_services orelse return;
    var line: [160]u8 = undefined;
    const text = std.fmt.bufPrint(&line, "\r\nPro EFI stopped - {s} / {s}\r\nReturning to Ubuntu.\r\n", .{ agents.routes.step, @errorName(err) }) catch return;
    var wide: [160:0]u16 = undefined;
    for (text, 0..) |b, i| wide[i] = b;
    wide[text.len] = 0;
    _ = con.outputString(&wide) catch return;
    bs.stall(8_000_000) catch {};
}
