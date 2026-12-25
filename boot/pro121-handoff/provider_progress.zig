// The dedicated provider profile may reset before the kernel can save
// anything. Use only the existing firmware text console, with no disk,
// variable, mode or direct framebuffer access. Never call from ExitBootServices.
const std = @import("std");
const efi = std.os.uefi;
const enabled = @hasDecl(@import("root"), "provider_survey");

pub var last: []const u8 = "entry";

pub fn show(comptime label: []const u8) void {
    if (!enabled) return;
    if (@hasDecl(@import("root"), "hold_failure")) last = label;
    if (@hasDecl(@import("root"), "grub_report")) return;
    const console = efi.system_table.con_out orelse return;
    const bs = efi.system_table.boot_services orelse return;
    const text = std.unicode.utf8ToUtf16LeStringLiteral("\r\nPRO STEP " ++ label ++ "\r\n");
    _ = console.outputString(text) catch return;
    // Allow the operator to read the last step even after an immediate reset.
    bs.stall(1_500_000) catch {};
}

pub fn output(index: usize) void {
    switch (index) {
        0 => show("03.1  Graphics output 1"),
        1 => show("03.2  Graphics output 2"),
        2 => show("03.3  Graphics output 3"),
        3 => show("03.4  Graphics output 4"),
        else => unreachable, // trace() already bounded the output count.
    }
}
