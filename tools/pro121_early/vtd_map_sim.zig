// Disposable Q35 fixture. Only GetMemoryMap is needed from EFI. Neither
// numeric target is allocated, initialized or used as an address to read.
const std = @import("std");
const efi = std.os.uefi;
const m = @import("vtd_map.zig");
var scratch: m.Scratch = undefined;
var a: [128 * 1024]u8 align(8) = undefined;
var b: [128 * 1024]u8 align(8) = undefined;

fn view(info: efi.tables.MemoryMapInfo, bytes: []const u8) !m.Map {
    const stride = info.descriptor_size;
    if (stride < @sizeOf(efi.tables.MemoryDescriptor) or stride % 8 != 0 or stride > 256 or
        info.len > bytes.len / stride or info.len > 4096 or info.descriptor_version != 1)
        return error.BadGuestMap;
    return .{ .bytes = bytes[0 .. info.len * stride], .stride = stride, .version = info.descriptor_version };
}

fn exercise(bs: *efi.tables.BootServices) !void {
    const first = try bs.getMemoryMap(&a);
    const second = try bs.getMemoryMap(&b);
    const before = try view(first.info, &a);
    const after = try view(second.info, &b);

    // Use the guest's independent typed iterator to pick test numbers and
    // cross-check the wire decoder. These are not actual remapper locations.
    var nvs: ?u64 = null;
    var free: ?u64 = null;
    var it = first.iterator();
    while (it.next()) |row| {
        if (row.physical_start == 0) continue;
        if (row.type == .acpi_memory_nvs) nvs = row.physical_start;
        if (row.type == .conventional_memory and row.number_of_pages >= 256)
            free = row.physical_start;
    }
    const regs = m.Registers{
        .root = nvs orelse return error.NoNvs,
        .irta = (free orelse return error.NoConventionalSpan) | 15,
    };
    const result = try m.compare(.{ .regs = regs, .map = before }, .{ .regs = regs, .map = after }, &scratch);
    if (!result.root.complete() or result.root.kind != .acpi_memory_nvs or
        !result.interrupt.complete() or result.interrupt.pages != 256 or
        result.interrupt.kind != .conventional_memory) return error.WrongGuestTypes;

    // Both targets are above the 512 MiB guest's RAM. Introduce a one-page
    // gap and a boundary change using only synthetic descriptor records.
    const Row = extern struct { kind: u64 = 10, start: u64, virt: u64 = 0, pages: u64, attrs: u64 = 8 };
    const high = m.Registers{ .root = 0x100123000, .irta = 0x20045680f };
    const rows = [_]Row{
        .{ .start = 0x2004d7000, .pages = 127 },
        .{ .start = high.root, .pages = 1 },
        .{ .start = 0x200456000, .pages = 128 },
    };
    const x = m.Snapshot{ .regs = high, .map = .{
        .version = 1,
        .stride = @sizeOf(Row),
        .bytes = std.mem.sliceAsBytes(&rows),
    } };
    const gap = try m.compare(x, x, &scratch);
    if (!gap.eime or !gap.root.complete() or gap.interrupt.complete() or
        gap.interrupt.covered != 255 or gap.interrupt.segments != 2) return error.MissedHole;
    var changed = rows;
    changed[2].pages += 1;
    var y = x;
    y.map.bytes = std.mem.sliceAsBytes(&changed);
    if (m.compare(x, y, &scratch)) |_| return error.MissedDrift else |err| if (err != error.DescriptorDrift) return err;
}

fn trace(msg: []const u8) void {
    for (msg) |byte| asm volatile ("outb %[b], %[port]"
        :
        : [b] "{al}" (byte),
          [port] "{dx}" (@as(u16, 0xe9)),
    );
}
fn finish(code: u32) void {
    asm volatile ("outl %[v], %[port]"
        :
        : [v] "{eax}" (code),
          [port] "{dx}" (@as(u16, 0xf4)),
    );
}
pub fn main() efi.Status {
    var features: u32 = undefined;
    asm volatile ("cpuid"
        : [_] "={ecx}" (features),
        : [_] "{eax}" (@as(u32, 1)),
        : .{ .eax = true, .ebx = true, .edx = true });
    if (features >> 31 == 0) return .unsupported;
    exercise(efi.system_table.boot_services orelse return .unsupported) catch |err| {
        trace("FAIL ");
        trace(@errorName(err));
        trace("\n");
        finish(1);
        return .aborted;
    };
    trace("PASS EFI maps=2 root=NVS interrupt=conventional pages=256 gap=1 drift=rejected\n");
    finish(0x10);
    return .success;
}
