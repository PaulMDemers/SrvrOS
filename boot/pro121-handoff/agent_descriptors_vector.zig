const efi = @import("std").os.uefi;
// Q35 only. The model and synthetic legacy reader are always paired.
const inner = @import("agent_descriptors.zig");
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
pub var measurement: []const u8 = "";

// Check the same wire adapter against OVMF's actual service independently
// of the modeled Pro callbacks. These integers never become pointers.
pub fn guestMaps(bs: *efi.tables.BootServices, storage: *@import("legacy_descriptors.zig").Bracket) !void {
    // Exercise the entire loader-reserved scratch section in the VM.
    // No target address is involved. This runs only in the vector.
    const bytes: *volatile [@sizeOf(@TypeOf(storage.*))]u8 = @ptrCast(storage);
    @memset(bytes, 0xa5);
    for (0..bytes.len) |i| if (bytes[i] != 0xa5) return error.ScratchWrite;
    storage.clear();
    for (0..bytes.len) |i| if (bytes[i] != 0) return error.ScratchClear;
    defer storage.clear();
    _ = try storage.fetch(bs);
    const before = try storage.fetch(bs);
    _ = try storage.fetch(bs);
    var nvs: ?u64 = null;
    var conventional: ?u64 = null;
    var rows = before.iterator();
    while (rows.next()) |row| {
        if (row.physical_start == 0) continue;
        if (row.type == .acpi_memory_nvs) nvs = row.physical_start;
        if (row.type == .conventional_memory and row.number_of_pages >= 256)
            conventional = row.physical_start;
    }
    const result = try storage.classify(.{
        .version = 0x10,
        .cap = 0x00d2008c20660462,
        .ecap = 0x00f010da,
        .gsts = 0xc3000000,
        .root = nvs orelse return error.NoGuestNvs,
        .irta = (conventional orelse return error.NoGuestRam) | 15,
    });
    if (!result.root.complete() or result.root.kind != .acpi_memory_nvs or
        !result.interrupt.complete() or result.interrupt.kind != .conventional_memory or
        result.interrupt.pages != 256) return error.GuestMapMismatch;
    @import("child.zig").trace("OVMF maps verified\n");
}
