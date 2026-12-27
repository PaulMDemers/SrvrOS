// Q35 only. Reserve scratch for the diagnostic loader before its final map.
const efi = @import("std").os.uefi;
const exit = @import("exit.zig");
pub const main = exit.main;
pub const observeBeforeLoader = exit.observeBeforeLoader;
pub const source_loader = true;

pub fn markExit(bs: *efi.tables.BootServices, child: efi.Handle, root: u64) !efi.Event {
    const scratch = try bs.allocatePages(.{ .address = @ptrFromInt(0x8b800000) }, .acpi_memory_nvs, 4);
    errdefer bs.freePages(scratch) catch @panic("Q35 scratch");
    @memset(@import("std").mem.sliceAsBytes(scratch), 0);
    const arm: *u64 = @ptrFromInt(root + @import("peer_root").arena_pages * 4096 + 2152);
    arm.* = 0x5133354c4f414445;
    return try exit.markExit(bs, child, root);
}
