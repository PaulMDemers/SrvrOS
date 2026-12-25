// Pro12,1 photo diagnostic. Never return a failure to a boot manager
// that may clear the display or continue with its default entry.
const std = @import("std");
const efi = std.os.uefi;
pub const provider_survey = true;
pub const hold_failure = true;
pub const agents = @import("agents.zig");
pub const main = @import("observer.zig").main;

fn message(text: []const u8) void {
    const con = efi.system_table.con_out orelse return;
    var wide: [256:0]u16 = undefined;
    if (text.len >= wide.len) return;
    for (text, 0..) |b, i| wide[i] = b;
    wide[text.len] = 0;
    _ = con.outputString(&wide) catch {};
}

pub fn reportRefusal(err: anyerror) noreturn {
    // Only on the terminal failure path, never during a successful survey.
    // Do not use runtime variables, disk, mode changes or a timed reboot.
    var line: [240]u8 = undefined;
    message(std.fmt.bufPrint(
        &line,
        "\r\nPRO HALTED - {s} / {s}\r\nLast step {s}\r\n",
        .{ agents.routes.step, @errorName(err), @import("provider_progress.zig").last },
    ) catch "\r\nPRO HALTED\r\n");
    if (efi.system_table.boot_services) |bs| {
        bs.setWatchdogTimer(0, 0, null) catch message("Firmware timer cancellation failed.\r\n");
    }
    message("Photograph this screen. Then power off and restart for Ubuntu.\r\n");
    while (true) asm volatile ("cli; hlt");
}
