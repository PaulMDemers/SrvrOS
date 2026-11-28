// Inventory the selected Intel GPU through EFI Boot Services before Limine.
// The only write is to a pre-existing, seeded receipt on the application's ESP.
const std = @import("std");
const efi = std.os.uefi;
const Services = efi.tables.BootServices;
const Handle = efi.Handle;
const Status = efi.Status;
const File = efi.protocol.File;
const Gop = efi.protocol.GraphicsOutput;
const cc = efi.cc;

// These values are part of the v2 receipt format.
const Phase = enum(u8) {
    pci_handles = 1,
    pci_open = 2,
    pci_location = 3,
    pci_identity = 4,
    pci_aperture = 5,
    gop_handles = 6,
    gop_open = 7,
    gop_mode = 8,
    protocol_list = 9,
    protocol_inventory = 10,
    protocol_opens = 11,
    receipt = 12,
};
const Code = enum(u8) {
    efi_service = 1,
    missing_interface = 2,
    limit = 3,
    duplicate = 4,
    invalid_field = 5,
    receipt_full = 6,
};

const Diagnostic = struct {
    phase: Phase = .receipt,
    code: Code = .receipt_full,
    status: Status = .success,

    fn fail(self: *Diagnostic, code: Code) error{Unavailable} {
        self.code = code;
        return error.Unavailable;
    }

    fn check(self: *Diagnostic, status: Status) !void {
        if (status == .success) return;
        self.status = status;
        return self.fail(.efi_service);
    }
};

const Pci = extern struct {
    before_config: [6]usize,
    config_read: *const fn (*Pci, u32, u32, usize, *u32) callconv(cc) Status,
    before_location: [7]usize,
    location: *const fn (*Pci, *usize, *usize, *usize, *usize) callconv(cc) Status,

    pub const guid: efi.Guid align(8) = .{
        .time_low = 0x4cf5b200,
        .time_mid = 0x68b8,
        .time_high_and_version = 0x4ca5,
        .clock_seq_high_and_reserved = 0x9e,
        .clock_seq_low = 0xec,
        .node = .{ 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a },
    };

    fn read(p: *Pci, offset: u32, diagnostic: *Diagnostic) !u32 {
        var value: u32 = undefined;
        try diagnostic.check(p.config_read(p, 2, offset, 1, &value));
        return value;
    }
};

const DriverBinding = extern struct {
    callbacks: [3]usize,
    version: u32,
    image_handle: Handle,
    binding_handle: Handle,

    pub const guid: efi.Guid align(8) = .{
        .time_low = 0x18a031ab,
        .time_mid = 0xb443,
        .time_high_and_version = 0x4d1a,
        .clock_seq_high_and_reserved = 0xa5,
        .clock_seq_low = 0xc0,
        .node = .{ 0x0c, 0x09, 0x26, 0x1e, 0x9f, 0x71 },
    };
};

const Handles = struct {
    entries: [24]Handle = undefined,
    count: usize = 0,

    fn add(self: *Handles, handle: ?Handle, diagnostic: *Diagnostic) !usize {
        const h = handle orelse return 0;
        if (std.mem.indexOfScalar(Handle, self.entries[0..self.count], h)) |index| return index + 1;
        if (self.count == self.entries.len) return diagnostic.fail(.limit);
        self.entries[self.count] = h;
        self.count += 1;
        return self.count;
    }
};

fn get(comptime Protocol: type, bs: *Services, h: Handle) !*Protocol {
    return (try bs.openProtocol(Protocol, h, .{ .get_protocol = .{} })) orelse error.MissingInterface;
}

fn open(comptime Protocol: type, bs: *Services, h: Handle, diagnostic: *Diagnostic) !*Protocol {
    var interface: ?*anyopaque = null;
    try diagnostic.check(bs._openProtocol(h, &Protocol.guid, &interface, null, null, .get_protocol));
    return @ptrCast(@alignCast(interface orelse return diagnostic.fail(.missing_interface)));
}

fn locate(bs: *Services, id: *const efi.Guid, diagnostic: *Diagnostic) !?[]Handle {
    var handles: ?[*]Handle = null;
    var count: usize = 0;
    const status = bs._locateHandleBuffer(.by_protocol, id, null, &count, @ptrCast(&handles));
    if (status == .not_found) return null;
    try diagnostic.check(status);
    return (handles orelse return diagnostic.fail(.missing_interface))[0..count];
}

fn driverFile(bs: *Services, h: Handle) ?efi.Guid {
    const binding = get(DriverBinding, bs, h) catch null;
    const image = get(efi.protocol.LoadedImage, bs, if (binding) |b| b.image_handle else h) catch return null;
    var node = @as(*const ?*efi.protocol.DevicePath, @ptrCast(&image.file_path)).* orelse return null;
    var remaining: usize = 4096;
    while (remaining >= 4 and node.type != .end) {
        const length = node.length;
        if (length < 4 or length > remaining) return null;
        const bytes: [*]const u8 = @ptrCast(node);
        if (node.type == .media and node.subtype == 6 and length == 20)
            return @bitCast(bytes[4..20].*);
        remaining -= length;
        node = @ptrFromInt(@intFromPtr(node) + length);
    }
    return null;
}

fn controller(bs: *Services, diagnostic: *Diagnostic) !?Handle {
    diagnostic.phase = .pci_handles;
    const candidates = (try locate(bs, &Pci.guid, diagnostic)) orelse return null;
    defer bs.freePool(@ptrCast(candidates.ptr)) catch {};
    if (candidates.len > 128) return diagnostic.fail(.limit);
    var found: ?Handle = null;
    for (candidates) |h| {
        diagnostic.phase = .pci_open;
        const pci = try open(Pci, bs, h, diagnostic);
        var segment: usize = undefined;
        var bus: usize = undefined;
        var device: usize = undefined;
        var function: usize = undefined;
        diagnostic.phase = .pci_location;
        try diagnostic.check(pci.location(pci, &segment, &bus, &device, &function));
        if (segment != 0 or bus != 0 or device != 2 or function != 0) continue;
        diagnostic.phase = .pci_identity;
        if (found != null) return diagnostic.fail(.duplicate);
        if (try pci.read(0, diagnostic) != 0x0a268086 or try pci.read(8, diagnostic) != 0x03000009 or
            try pci.read(0x2c, diagnostic) != 0x011a106b)
            return null;
        found = h;
    }
    return found;
}

fn writeProtocols(bs: *Services, handles: *Handles, index: usize, w: *std.Io.Writer, diagnostic: *Diagnostic) !void {
    const h = handles.entries[index - 1];
    diagnostic.phase = .protocol_list;
    var protocols: ?[*]*const efi.Guid = null;
    var protocol_count: usize = 0;
    try diagnostic.check(bs._protocolsPerHandle(h, @ptrCast(&protocols), &protocol_count));
    const protocol_buffer = protocols orelse return diagnostic.fail(.missing_interface);
    defer bs.freePool(@ptrCast(protocol_buffer)) catch {};
    if (protocol_count == 0 or protocol_count > 32) return diagnostic.fail(.limit);
    const ids = protocol_buffer[0..protocol_count];
    for (ids, 0..) |id, pos| {
        diagnostic.phase = .protocol_inventory;
        for (ids[0..pos]) |other| {
            if (id.eql(other.*)) return diagnostic.fail(.duplicate);
        }
        try w.print("protocol {d} {f}\n", .{ index, id.* });
        // Only enumerate the controller's relationships. The additional
        // handles are leaves in this inventory, even if they have clients.
        if (index != 1) continue;
        diagnostic.phase = .protocol_opens;
        var opens: ?[*]efi.tables.ProtocolInformationEntry = null;
        var count: usize = 0;
        const status = bs._openProtocolInformation(h, id, @ptrCast(&opens), &count);
        if (status == .not_found) continue;
        try diagnostic.check(status);
        defer if (opens) |buffer| bs.freePool(@ptrCast(buffer)) catch {};
        if (count == 0) continue;
        if (count > 16) return diagnostic.fail(.limit);
        const entries = opens orelse return diagnostic.fail(.missing_interface);
        for (entries[0..count]) |op| {
            const attributes = @intFromEnum(op.attributes);
            if (attributes & 0x18 == 0) continue; // BY_DRIVER or BY_CHILD_CONTROLLER
            const agent = try handles.add(op.agent_handle, diagnostic);
            const child = try handles.add(op.controller_handle, diagnostic);
            if (agent == 0 or child == 0 or op.open_count == 0) return diagnostic.fail(.invalid_field);
            try w.print("open {f} {d} {d} {x} {d}\n", .{ id.*, agent, child, attributes, op.open_count });
        }
    }
    if (index != 1) {
        diagnostic.phase = .protocol_inventory;
        if (driverFile(bs, h)) |id| try w.print("image {d} {f}\n", .{ index, id });
    }
}

fn writeGops(bs: *Services, handles: *Handles, aperture: u64, w: *std.Io.Writer, diagnostic: *Diagnostic) !usize {
    diagnostic.phase = .gop_handles;
    const candidates = (try locate(bs, &Gop.guid, diagnostic)) orelse return 0;
    defer bs.freePool(@ptrCast(candidates.ptr)) catch {};
    if (candidates.len > 16) return diagnostic.fail(.limit);
    var matched: usize = 0;
    for (candidates) |h| {
        diagnostic.phase = .gop_open;
        const gop = try open(Gop, bs, h, diagnostic);
        diagnostic.phase = .gop_mode;
        const mode_ptr = @as(*const ?*Gop.Mode, @ptrCast(&gop.mode)).* orelse continue;
        const mode = mode_ptr.*;
        if (mode.mode >= mode.max_mode or mode.size_of_info < @sizeOf(Gop.Mode.Info)) continue;
        const info_ptr = @as(*const ?*Gop.Mode.Info, @ptrCast(&mode.info)).* orelse continue;
        const info = info_ptr.*;
        if (info.horizontal_resolution != 1366 or info.vertical_resolution != 768) continue;
        if (mode.frame_buffer_base < aperture or mode.frame_buffer_base - aperture >= 0x10000000 or
            mode.frame_buffer_size == 0 or mode.frame_buffer_size > 0x10000000 - (mode.frame_buffer_base - aperture)) continue;
        if (info.pixels_per_scan_line < 1366 or info.pixels_per_scan_line > 8192)
            return diagnostic.fail(.invalid_field);
        const index = try handles.add(h, diagnostic);
        matched += 1;
        const console = h == efi.system_table.console_out_handle;
        try w.print("gop {d} {x} {x} {d} {d}\n", .{
            index, mode.frame_buffer_base, mode.frame_buffer_size, info.pixels_per_scan_line, @intFromBool(console),
        });
    }
    return matched;
}

fn capture(bs: *Services, w: *std.Io.Writer, diagnostic: *Diagnostic) !void {
    const h = (try controller(bs, diagnostic)) orelse {
        diagnostic.phase = .receipt;
        try w.writeAll("absent\n");
        return;
    };
    diagnostic.phase = .pci_open;
    const pci = try open(Pci, bs, h, diagnostic);
    diagnostic.phase = .pci_aperture;
    const bar = try pci.read(0x18, diagnostic);
    const aperture = (@as(u64, try pci.read(0x1c, diagnostic)) << 32) | (bar & 0xfffffff0);
    if (bar & 7 != 4 or aperture == 0 or aperture & 0xfffffff != 0 or (try pci.read(4, diagnostic)) & 2 == 0)
        return diagnostic.fail(.invalid_field);
    try w.print("igd {x}\n", .{aperture});
    var handles: Handles = .{};
    _ = try handles.add(h, diagnostic);
    const gops = try writeGops(bs, &handles, aperture, w, diagnostic);
    var index: usize = 1;
    while (index <= handles.count) : (index += 1) try writeProtocols(bs, &handles, index, w, diagnostic);
    diagnostic.phase = .receipt;
    try w.print("complete {d} {d}\n", .{ handles.count, gops });
}

pub fn receipt(bs: *Services) !void {
    const image = try get(efi.protocol.LoadedImage, bs, efi.handle);
    const fs = try get(efi.protocol.SimpleFileSystem, bs, image.device_handle orelse return error.NoDevice);
    const root = try fs.openVolume();
    defer root.close() catch {};
    const path = std.unicode.utf8ToUtf16LeStringLiteral("\\HSW-EFI.LOG");
    const file = try root.open(path, .read_write, .{});
    defer file.close() catch {};

    const prefix = "SRVROS-HSW-EFI-V2 ";
    const header_size = prefix.len + 16 + 1 + 32 + 1;
    var seed: [4097]u8 = undefined;
    if (try file.read(&seed) != 4096 or !std.mem.startsWith(u8, &seed, prefix) or
        seed[prefix.len + 16] != ' ' or seed[header_size - 1] != '\n' or
        !std.mem.allEqual(u8, seed[header_size..4096], 0)) return error.InvalidSeed;
    for (seed[prefix.len .. header_size - 1], 0..) |c, index| {
        if (index != 16 and !std.ascii.isDigit(c) and (c < 'a' or c > 'f')) return error.InvalidSeed;
    }

    var output = [_]u8{0} ** 4096;
    @memcpy(output[0..header_size], seed[0..header_size]);
    const body_end = output.len - "end 00000000\n".len;
    var writer = std.Io.Writer.fixed(output[header_size..body_end]);
    var diagnostic: Diagnostic = .{};
    capture(bs, &writer, &diagnostic) catch {
        @memset(output[header_size..], 0);
        writer = std.Io.Writer.fixed(output[header_size..body_end]);
        try writer.print("unavailable {x:0>2} {x:0>2} {x:0>16}\n", .{
            @intFromEnum(diagnostic.phase), @intFromEnum(diagnostic.code), @intFromEnum(diagnostic.status),
        });
    };
    const checksum = std.hash.Crc32.hash(writer.buffered());
    _ = try std.fmt.bufPrint(output[header_size + writer.end ..], "end {x:0>8}\n", .{checksum});

    try file.setPosition(0);
    if (try file.write(&output) != output.len) return error.ShortWrite;
    try file.flush();
}

pub fn main() Status {
    receipt(efi.system_table.boot_services orelse return .unsupported) catch return .device_error;
    return .success;
}
