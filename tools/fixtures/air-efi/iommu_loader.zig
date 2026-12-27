// Disposable Q35 predecessor of Limine. The host fixture programs VT-d while
// this image is waiting. EFI and the kernel never access Intel GPU registers.
const std = @import("std");
const efi = std.os.uefi;
const peer = @import("peer_root");
const clone_base = 0x8e000000;

const PreparedPages = struct {
    base: u64,

    pub fn page(self: PreparedPages, address: u64) ?*const volatile peer.audit.Page {
        if (address < self.base or address - self.base >= peer.arena_pages * 4096 or address % 4096 != 0)
            return null;
        return @ptrFromInt(address);
    }
};

fn debug(bytes: []const u8) void {
    for (bytes) |value| asm volatile ("outb %[value], %[port]"
        :
        : [value] "{al}" (value),
          [port] "{dx}" (@as(u16, 0xe9)),
    );
}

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

fn chainload() !efi.Status {
    const bs = efi.system_table.boot_services orelse return error.NoBootServices;
    if (try peer.hostBridgeId(bs) != 0x29c08086) return error.WrongRootBridge;
    debug("srvr-iommu-efi segment zero root bridge verified\n");
    const image = (try bs.openProtocol(efi.protocol.LoadedImage, efi.handle, .{ .get_protocol = .{} })) orelse return error.NoImage;
    const device = image.device_handle orelse return error.NoDevice;
    const volume = (try bs.openProtocol(efi.protocol.DevicePath, device, .{ .get_protocol = .{} })) orelse return error.NoDevicePath;
    var storage: [512]u8 align(8) = undefined;
    const native_path = try loaderPath(volume, &storage, std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\srvros\\0000000000000001\\loader\\AIRPEER.EFI"));
    const native = try bs.loadImage(false, efi.handle, .{ .device_path = native_path });
    if ((try bs.startImage(native)).code != .unsupported) return error.ForeignHardwareAccepted;
    debug("srvr-iommu-efi native refused foreign hardware\n");
    const path = try loaderPath(volume, &storage, std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\srvros\\0000000000000001\\loader\\BOOTX64.EFI"));
    const child = try bs.loadImage(false, efi.handle, .{ .device_path = path });
    var line: [80]u8 = undefined;

    // Reserve the emulated destinations before QTest places its DMA markers.
    for ([_]usize{ 0x8c001000, 0x8d081000, 0x8d64c000, 0x90000000 }) |address| {
        const page: [*]align(4096) efi.Page = @ptrFromInt(address);
        _ = bs.allocatePages(.{ .address = page }, .acpi_memory_nvs, 1) catch |err| {
            debug(try std.fmt.bufPrint(&line, "srvr-iommu-efi cannot reserve {x}\n", .{address}));
            return err;
        };
    }
    // Prepare the same Air table policy in EFI. QTest activates this root
    // only on the disposable emulated remapper.
    const prepared = try peer.prepare(bs, 0x8c001000, .{
        .unit = 0xfed91000,
        .status = 0xc3000000,
        .root = 0x8afa8000,
        .irta = 0x8afa7007,
    });
    prepared.recordGraphics(.{ .tag = undefined, .command = 7, .request = 0x10000, .ack = 0, .mmio = 1 });
    try prepared.publish(bs);
    // The alternate arena is RAM in Q35 and is already excluded by the emulated remapper's table.
    // This address is part of reserved graphics backing on the physical Air.
    const alternate = try bs.allocatePages(.{ .address = @ptrFromInt(clone_base) }, .acpi_memory_nvs, peer.arena_pages);
    const scratch = try bs.allocatePages(.any, .loader_data, peer.audit.max_pages);
    errdefer bs.freePages(scratch) catch {};
    const original = @intFromPtr(prepared.pages.ptr);
    const reader: PreparedPages = .{ .base = original };
    const clone: [*]peer.audit.Page = @ptrCast(alternate.ptr);
    const used = try peer.audit.cloneTree(reader, original, 1 << 2, @ptrCast(scratch.ptr), clone_base,
        clone[0..alternate.len], null);
    try bs.freePages(scratch);
    const arenas = peer.reserveArenas(bs);
    _ = try bs.allocatePages(.{ .address = @ptrFromInt(0x8afa7000) }, .acpi_memory_nvs, 1);
    var lifetime = std.mem.zeroes(peer.Lifetime);
    for (arenas, 0..) |arena, index| lifetime.arena[index] = @intFromPtr((arena orelse return error.NoTestArena).ptr);
    lifetime.irta_begin = 0x8afa7000;
    lifetime.irta_end = 0x8afa8000;
    lifetime.irta_type = @intFromEnum(efi.tables.MemoryType.acpi_memory_nvs);
    lifetime.audit_digest = 1;
    // Test the production NVS receipt with an independent, unpublished empty root.
    const receipt_arena = arenas[0].?;
    @memset(&receipt_arena[0], 0);
    lifetime.audit_pages = 1;
    prepared.recordLifetime(lifetime);
    prepared.recordClone(try peer.sealClone(receipt_arena, 1, lifetime.audit_digest));
    debug(try std.fmt.bufPrint(&line, "srvr-iommu-efi clone={x} pages={d}\n", .{ clone_base, used }));
    // Optional Pro Q35 fixture only. Keep this event alive through StartImage.
    const fixture = @import("root");
    const event: ?efi.Event = if (@hasDecl(fixture, "markExit"))
        try fixture.markExit(bs, child, original)
    else
        null;
    defer if (event) |e| bs.closeEvent(e) catch @panic("Q35 event still registered");
    debug(try std.fmt.bufPrint(&line, "srvr-iommu-efi root={x}\n", .{@intFromPtr(prepared.pages.ptr)}));
    const gate: *const volatile u8 = &prepared.pages[peer.arena_pages][peer.scratch_offset + 8];
    while (gate.* == 0) asm volatile ("pause");
    if (gate.* != 1) return error.BadGate;
    if (@hasDecl(@import("root"), "observeBeforeLoader")) {
        const gsts = try @import("root").observeBeforeLoader(bs, original);
        debug(try std.fmt.bufPrint(&line, "pro121-q35-efi stable=2 root=match irta=match gsts={x:0>8}\n", .{gsts}));
    }
    const result = try bs.startImage(child);
    return result.code;
}

pub fn main() efi.Status {
    debug("srvr-iommu-efi entered\n");
    return chainload() catch |err| {
        debug(@errorName(err));
        debug("\n");
        return .aborted;
    };
}
