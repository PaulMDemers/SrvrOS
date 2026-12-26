// Q35 only. These are tagged test pages, never executable translation tables.
const std = @import("std");
const efi = std.os.uefi;
const bs_t = efi.tables.BootServices;
const slots: *[301]u64 = @ptrFromInt(0x18000000);
var scratch: [131072]u8 align(8) = undefined;

fn kind(i: usize) efi.tables.MemoryType {
    return if (i == 0 or i == 296) .reserved_memory_type else .boot_services_data;
}

fn claim(bs: *bs_t, index: usize, count: usize) !void {
    const pages = try bs.allocatePages(.{ .max_address = @ptrFromInt(0xfffff000) }, kind(index), count);
    for (pages, index..) |*p, i| {
        slots[i] = @intFromPtr(p);
        @memset(p, @intCast(1 + i % 251));
    }
}

pub fn prepare(bs: *bs_t) !void {
    const marker = try bs.allocatePages(.{ .address = @ptrFromInt(@intFromPtr(slots)) }, .acpi_memory_nvs, 1);
    @memset(&marker[0], 0);
    try claim(bs, 0, 1); // Root
    try claim(bs, 1, 256); // One contiguous bus-context array
    // Example four-level path for the 72 MiB graphics RMRR, then one more
    // independent 4 KiB mapping after the interrupt page. Counts are synthetic.
    for (257..301) |i| try claim(bs, i, 1);
    try verify(bs);
}

pub fn verify(bs: *bs_t) !void {
    const map = try bs.getMemoryMap(&scratch);
    for (slots, 0..) |pa, i| {
        if (pa == 0 or pa > 0xfffff000 or pa % 4096 != 0) return error.BadAddress;
        var it = map.iterator();
        var found = false;
        while (it.next()) |r| {
            if (pa < r.physical_start or (pa - r.physical_start) / 4096 >= r.number_of_pages) continue;
            if (found or r.type != kind(i)) return error.BadCoverage;
            found = true;
        }
        if (!found) return error.Hole;
        const p: *const volatile [4096]u8 = @ptrFromInt(pa);
        for (0..4096) |k| if (p[k] != 1 + i % 251) return error.Drift;
    }
}
