// Q35 only. Simulate a cooperating EFI provider which owns its RAM from
// creation. Never allocate over a discovered table or program a remapper.
const std = @import("std");
const efi = std.os.uefi;
const peer = @import("peer_root");
const raw = @embedFile("tree");
const fault = @embedFile("scenario");
const gap = std.mem.eql(u8, fault, "gap");
const changed = std.mem.eql(u8, fault, "changed");
const missing_context = std.mem.eql(u8, fault, "context");
const missing_child = std.mem.eql(u8, fault, "child");
const reserved = std.mem.eql(u8, fault, "reserved") or missing_child or missing_context;
const root = 0x120000000;
const interrupt = root + 255 * 4096;
var scratch: [131072]u8 align(8) = undefined;

fn say(s: []const u8) void {
    for (s) |c| asm volatile ("outb %[c], %[port]"
        :
        : [c] "{al}" (c),
          [port] "{dx}" (@as(u16, 0xe9)),
    );
}

fn kind(i: usize) efi.tables.MemoryType {
    if ((gap and i == 11) or (missing_child and i == 10) or (missing_context and i == 1)) return .loader_data;
    return if (reserved) .reserved_memory_type else .acpi_memory_nvs;
}

fn verify(bs: *efi.tables.BootServices) !void {
    const map = try bs.getMemoryMap(&scratch);
    for (0..12) |i| {
        const addr: u64 = if (i == 11) interrupt else root + i * 4096;
        var it = map.iterator();
        var found = false;
        while (it.next()) |r| {
            const start = r.physical_start;
            if (r.number_of_pages > (std.math.maxInt(u64) - start) / 4096) return error.Wrap;
            const end = start + 4096 * r.number_of_pages;
            if (start >= addr + 4096 or end <= addr) continue;
            if (found or start > addr or end < addr + 4096 or r.type != kind(i)) return error.Overlap;
            if (r.type == .reserved_memory_type and @as(u64, @bitCast(r.attribute)) != 0xf)
                return error.Attributes;
            found = true;
        }
        if (!found) return error.Hole;
    }
    const pages: *const volatile [raw.len]u8 = @ptrFromInt(root);
    for (0..raw.len) |i| if (pages[i] != raw[i]) return error.Drift;
    const last: *const volatile [4096]u8 = @ptrFromInt(interrupt);
    for (0..4096) |i| if (last[i] != (if (reserved) 0xa5 else 0)) return error.IrtaDrift;
}

// Same bounded volume path construction as the Air Q35 fixture.
fn loaderPath(volume: *const efi.protocol.DevicePath, storage: *[512]u8, child: []const u16) !*const efi.protocol.DevicePath {
    const file_size = 4 + 2 * (child.len + 1);
    if (file_size > storage.len - 4) return error.BadDevicePath;
    const source: [*]const u8 = @ptrCast(volume);
    var offset: usize = 0;
    while (offset + 4 <= storage.len - file_size) {
        const node = source + offset;
        const size = std.mem.readInt(u16, node[2..4], .little);
        if (size < 4 or offset + size > storage.len - file_size) break;
        if (node[0] == 0x7f) {
            if (node[1] != 0xff or size != 4) break;
            @memcpy(storage[0..offset], source[0..offset]);
            const file = storage[offset..][0..file_size];
            file[0..2].* = .{ 4, 4 }; // Media, file path.
            std.mem.writeInt(u16, file[2..4], @intCast(file_size), .little);
            @memcpy(file[4..][0 .. child.len * 2], std.mem.sliceAsBytes(child[0..child.len]));
            file[file_size - 2 ..][0..2].* = .{ 0, 0 };
            storage[offset + file_size ..][0..4].* = .{ 0x7f, 0xff, 4, 0 };
            return @ptrCast(storage);
        }
        offset += size;
    }
    return error.BadDevicePath;
}

fn load(bs: *efi.tables.BootServices) !efi.Handle {
    const image = (try bs.openProtocol(efi.protocol.LoadedImage, efi.handle, .{ .get_protocol = .{} })) orelse return error.NoImage;
    const device = image.device_handle orelse return error.NoDevice;
    const volume = (try bs.openProtocol(efi.protocol.DevicePath, device, .{ .get_protocol = .{} })) orelse return error.NoPath;
    var storage: [512]u8 align(8) = undefined;
    const path = try loaderPath(volume, &storage, std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\srvros\\0000000000000001\\loader\\BOOTX64.EFI"));
    return try bs.loadImage(false, efi.handle, .{ .device_path = path });
}

fn trial(bs: *efi.tables.BootServices) !void {
    if (comptime std.mem.eql(u8, fault, "firmware")) {
        const model = @import("firmware.zig");
        try model.prepare(bs);
        const child = try load(bs);
        try model.verify(bs);
        say("efi: reserved=2 boot-data=299 checked before StartImage\n");
        _ = try bs.startImage(child);
        return error.Returned;
    }
    if (raw.len != 11 * 4096) @compileError("wrong peer layout");
    if (reserved) {
        // Separate NVS handshake page for the external guest RAM checks.
        const gate = try bs.allocatePages(.{ .address = @ptrFromInt(root - 4096) }, .acpi_memory_nvs, 1);
        @memset(&gate[0], 0);
    }
    for (0..12) |i| {
        const addr = if (i == 11) interrupt else root + i * 4096;
        const table = try bs.allocatePages(.{ .address = @ptrFromInt(addr) }, kind(i), 1);
        if (@intFromPtr(table.ptr) != addr) return error.BadAddress;
        if (i == 11) {
            @memset(&table[0], if (reserved) 0xa5 else 0);
        } else {
            @memcpy(&table[0], raw[i * 4096 ..][0..4096]);
        }
    }
    try verify(bs);
    if (reserved) {
        say(if (missing_child or missing_context) "efi: 11 reserved + 1 loader data child\n" else "efi: 12 reserved before LoadImage\n");
    } else {
        say(if (gap) "efi: control 11 NVS + 1 loader data\n" else "efi: 12 NVS before LoadImage\n");
    }
    const child = try load(bs);
    // Neither exact-address competing request may acquire even one page.
    for ([_]u64{ root, root + 10 * 4096, interrupt }) |addr| {
        if (bs.allocatePages(.{ .address = @ptrFromInt(addr) }, .loader_data, 1)) |_| {
            return error.Stolen;
        } else |err| if (err != error.NotFound) return err;
    }
    try verify(bs);
    say("efi: conflicts refused=3 bytes intact before StartImage\n");
    if (changed) {
        const target: *volatile u8 = @ptrFromInt(root + 10 * 4096);
        target.* ^= 1;
        say("efi: injected peer drift\n");
    }
    _ = try bs.startImage(child);
    return error.Returned;
}

pub fn main() efi.Status {
    const bs = efi.system_table.boot_services orelse return .unsupported;
    if ((peer.hostBridgeId(bs) catch return .unsupported) != 0x29c08086) return .unsupported;
    trial(bs) catch |err| {
        say(@errorName(err));
        say("\n");
    };
    return .aborted;
}
