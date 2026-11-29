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

// These values are shared by the v2 and v3 receipt formats.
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

const Record = enum(u8) {
    absent = 0,
    unavailable = 1,
    inventory = 2,
    guid = 0x10,
    protocol = 0x11,
    relationship = 0x12,
    gop = 0x13,
    image = 0x14,
    complete = 0x15,
    coreeg2 = 0x16,
    panel = 0x17,
    exit_modules = 0x18,
};

// The inherited eDP transcoder and primary A words used by the kernel probe.
const panel_registers = [_]u64{ 0x7f008, 0x70180, 0x70188, 0x7019c, 0x701ac, 0x6001c };
const Panel = union(enum(u8)) {
    precondition: void = 0,
    read_failed: void = 1,
    display_unqualified: [2][panel_registers.len]u32 = 2,
    observed: [2][panel_registers.len]u32 = 3,
};

pub const eg2_private: efi.Guid = .{
    .time_low = 0x53cfeb0d,
    .time_mid = 0x9b9e,
    .time_high_and_version = 0x4d0a,
    .clock_seq_high_and_reserved = 0x90,
    .clock_seq_low = 0xb6,
    .node = .{ 0x02, 0x4a, 0x79, 0x90, 0x6a, 0x58 },
};
pub const coreeg2_file: efi.Guid = .{
    .time_low = 0x4ddeafa4,
    .time_mid = 0xf480,
    .time_high_and_version = 0x4b9d,
    .clock_seq_high_and_reserved = 0x88,
    .clock_seq_low = 0x9b,
    .node = .{ 0x1e, 0x3a, 0xe6, 0x60, 0x5b, 0xd6 },
};
pub const CoreMetadata = struct {
    version: u32,
    image_size: u32,
    code: u8,
    data: u8,
    callbacks: [3]u32,
};
const CoreRecord = union(enum(u8)) {
    not_observed: void = 0,
    ambiguous: void = 1,
    metadata_unavailable: u8 = 2,
    observed: struct { agent: u8, metadata: CoreMetadata } = 3,
};

// File identity and loaded PE metadata from the audited Air6,1 BIOS.
const exit_images = [_]struct { file: efi.Guid, size: u64, runtime: bool }{
    .{ // SaInitDxe
        .file = .{ .time_low = 0xde23acee, .time_mid = 0xcf55, .time_high_and_version = 0x4fb6, .clock_seq_high_and_reserved = 0xaa, .clock_seq_low = 0x77, .node = .{ 0x98, 0x4a, 0xb5, 0x3d, 0xe8, 0x11 } },
        .size = 0x9740,
        .runtime = false,
    },
    .{ // PchInitDxe
        .file = .{ .time_low = 0xde23acee, .time_mid = 0xcf55, .time_high_and_version = 0x4fb6, .clock_seq_high_and_reserved = 0xaa, .clock_seq_low = 0x77, .node = .{ 0x98, 0x4a, 0xb5, 0x3d, 0xe8, 0x23 } },
        .size = 0x12cc0,
        .runtime = false,
    },
    .{ // SmmControl
        .file = .{ .time_low = 0xa0bad9f7, .time_mid = 0xab78, .time_high_and_version = 0x491b, .clock_seq_high_and_reserved = 0xb5, .clock_seq_low = 0x83, .node = .{ 0xc5, 0x2b, 0x7f, 0x84, 0xb9, 0xe0 } },
        .size = 0xf20,
        .runtime = true,
    },
    .{ // SmmBaseRuntime
        .file = .{ .time_low = 0x5552575a, .time_mid = 0x7e00, .time_high_and_version = 0x4d61, .clock_seq_high_and_reserved = 0xa3, .clock_seq_low = 0xa4, .node = .{ 0xf7, 0x54, 0x73, 0x51, 0xb4, 0x9e } },
        .size = 0x49e0,
        .runtime = true,
    },
};
const ModuleState = enum(u8) { not_seen = 0, matched = 1, metadata_mismatch = 2, ambiguous = 3 };
const ExitModules = [exit_images.len]ModuleState;

pub const Encoder = struct {
    writer: *std.Io.Writer,
    guids: [256]efi.Guid = undefined,
    guid_count: usize = 0,

    fn guidIndex(self: *Encoder, guid: efi.Guid) !u8 {
        for (self.guids[0..self.guid_count], 0..) |existing, index| {
            if (guid.eql(existing)) return @intCast(index);
        }
        if (self.guid_count == self.guids.len) return error.WriteFailed;
        try self.writer.writeByte(@intFromEnum(Record.guid));
        try self.writer.writeAll(&@as([16]u8, @bitCast(guid)));
        const index: u8 = @intCast(self.guid_count);
        self.guids[self.guid_count] = guid;
        self.guid_count += 1;
        return index;
    }

    pub fn inventory(self: *Encoder, aperture: u64) !void {
        try self.writer.writeByte(@intFromEnum(Record.inventory));
        try self.writer.writeInt(u64, aperture, .little);
    }

    pub fn protocol(self: *Encoder, handle: u8, guid: efi.Guid) !void {
        const index = try self.guidIndex(guid);
        try self.writer.writeAll(&.{ @intFromEnum(Record.protocol), handle, index });
    }

    pub fn relationship(self: *Encoder, guid: efi.Guid, agent: u8, child: u8, attributes: u8, count: u32) !void {
        const index = try self.guidIndex(guid);
        try self.writer.writeAll(&.{ @intFromEnum(Record.relationship), index, agent, child, attributes });
        try self.writer.writeInt(u32, count, .little);
    }

    pub fn gop(self: *Encoder, handle: u8, base: u64, bytes: u32, stride: u16, console: bool) !void {
        try self.writer.writeAll(&.{ @intFromEnum(Record.gop), handle });
        try self.writer.writeInt(u64, base, .little);
        try self.writer.writeInt(u32, bytes, .little);
        try self.writer.writeInt(u16, stride, .little);
        try self.writer.writeByte(@intFromBool(console));
    }

    pub fn image(self: *Encoder, handle: u8, guid: efi.Guid) !void {
        const index = try self.guidIndex(guid);
        try self.writer.writeAll(&.{ @intFromEnum(Record.image), handle, index });
    }

    pub fn coreeg2(self: *Encoder, record: CoreRecord) !void {
        try self.writer.writeAll(&.{ @intFromEnum(Record.coreeg2), @intFromEnum(record) });
        switch (record) {
            .not_observed, .ambiguous => {},
            .metadata_unavailable => |agent| try self.writer.writeByte(agent),
            .observed => |row| {
                const metadata = row.metadata;
                try self.writer.writeAll(&.{ row.agent, metadata.code, metadata.data });
                try self.writer.writeInt(u32, metadata.version, .little);
                try self.writer.writeInt(u32, metadata.image_size, .little);
                for (metadata.callbacks) |offset| try self.writer.writeInt(u32, offset, .little);
            },
        }
    }

    pub fn panel(self: *Encoder, record: Panel) !void {
        try self.writer.writeAll(&.{ @intFromEnum(Record.panel), @intFromEnum(record) });
        switch (record) {
            .precondition, .read_failed => {},
            .observed, .display_unqualified => |samples| for (samples) |sample| {
                for (sample) |word| try self.writer.writeInt(u32, word, .little);
            },
        }
    }

    pub fn exitModules(self: *Encoder, states: ?ExitModules) !void {
        try self.writer.writeAll(&.{ @intFromEnum(Record.exit_modules), @intFromBool(states != null) });
        if (states) |observed| {
            for (observed) |state| try self.writer.writeByte(@intFromEnum(state));
        }
    }

    pub fn complete(self: *Encoder, handles: u8, gops: u8) !void {
        try self.writer.writeAll(&.{ @intFromEnum(Record.complete), handles, gops });
    }
};

const Pci = extern struct {
    poll: [2]usize,
    memory_read: *const fn (*Pci, u32, u8, u64, usize, *u32) callconv(cc) Status,
    memory_write_and_io: [3]usize,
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

fn panelSnapshot(pci: *Pci, gops: usize) Panel {
    if (gops == 0) return .precondition;
    var diagnostic: Diagnostic = .{};
    const bar = pci.read(0x10, &diagnostic) catch return .read_failed;
    const high = pci.read(0x14, &diagnostic) catch return .read_failed;
    const command = pci.read(4, &diagnostic) catch return .read_failed;
    if (bar & 0x3fffff != 4 or bar & 0xffc00000 == 0 or high != 0 or command & 2 == 0)
        return .precondition;

    var samples: [2][panel_registers.len]u32 = undefined;
    for (&samples) |*sample| {
        for (panel_registers, sample) |offset, *word| {
            if (pci.memory_read(pci, 2, 0, offset, 1, word) != .success or word.* == 0xffffffff)
                return .read_failed;
        }
    }
    const expected = [_]u32{ 0xc0000018, 0x98004400, 0x1600, 0, 0, 0x055502ff };
    if (!std.mem.eql(u32, &samples[0], &expected) or !std.mem.eql(u32, &samples[1], &expected))
        return .{ .display_unqualified = samples };
    return .{ .observed = samples };
}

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
    return imageFile(image);
}

fn imageFile(image: *efi.protocol.LoadedImage) ?efi.Guid {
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

fn observeExitModules(bs: *Services) ?ExitModules {
    const Image = efi.protocol.LoadedImage;
    var diagnostic: Diagnostic = .{};
    const candidates = (locate(bs, &Image.guid, &diagnostic) catch return null) orelse return null;
    defer bs.freePool(@ptrCast(candidates.ptr)) catch {};
    if (candidates.len > 256) return null;

    var states = [_]ModuleState{.not_seen} ** exit_images.len;
    for (candidates) |handle| {
        const image = get(Image, bs, handle) catch return null;
        const file = imageFile(image) orelse continue;
        for (&states, exit_images) |*state, expected| {
            if (!file.eql(expected.file)) continue;
            const code = @intFromEnum(image.image_code_type);
            const data = @intFromEnum(image.image_data_type);
            const memory_matches = if (expected.runtime) code == 5 and data == 6 else code == 3 and data == 4;
            state.* = if (state.* != .not_seen) .ambiguous else if (image.image_size == expected.size and
                @intFromPtr(image.image_base) != 0 and memory_matches) .matched else .metadata_mismatch;
            break;
        }
    }
    return states;
}

fn coreMetadata(bs: *Services, h: Handle) ?CoreMetadata {
    const binding = get(DriverBinding, bs, h) catch return null;
    if (binding.binding_handle != h) return null;
    const image = get(efi.protocol.LoadedImage, bs, binding.image_handle) catch return null;
    if (!(imageFile(image) orelse return null).eql(coreeg2_file)) return null;
    if (image.image_size == 0 or image.image_size > 4 * 1024 * 1024) return null;
    const code = @intFromEnum(image.image_code_type);
    const data = @intFromEnum(image.image_data_type);
    if (!((code == 3 and data == 4) or (code == 5 and data == 6))) return null;
    const base = @intFromPtr(image.image_base);
    if (base == 0) return null;
    var callbacks: [3]u32 = undefined;
    for (binding.callbacks, &callbacks) |address, *offset| {
        if (address <= base or address - base >= image.image_size) return null;
        offset.* = @intCast(address - base);
    }
    return .{ .version = binding.version, .image_size = @intCast(image.image_size), .code = @intCast(code), .data = @intCast(data), .callbacks = callbacks };
}

const CoreSelection = struct {
    agents: u32 = 0,
    matches: u32 = 0,

    fn bit(index: usize) u32 {
        return @as(u32, 1) << @as(u5, @intCast(index));
    }

    fn record(self: CoreSelection, bs: *Services, handles: *const Handles) CoreRecord {
        if (self.matches == 0) return .not_observed;
        if (@popCount(self.matches) != 1) return .ambiguous;
        const agent: u8 = @ctz(self.matches);
        const metadata = coreMetadata(bs, handles.entries[agent - 1]) orelse
            return .{ .metadata_unavailable = agent };
        return .{ .observed = .{ .agent = agent, .metadata = metadata } };
    }
};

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

fn writeProtocols(bs: *Services, handles: *Handles, index: usize, out: *Encoder, core: *CoreSelection, diagnostic: *Diagnostic) !void {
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
        try out.protocol(@intCast(index), id.*);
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
            if (attributes != 8 and attributes != 16 and attributes != 48)
                return diagnostic.fail(.invalid_field);
            try out.relationship(id.*, @intCast(agent), @intCast(child), @intCast(attributes), op.open_count);
            if (attributes & 16 != 0 and child == 1 and id.eql(eg2_private)) core.agents |= CoreSelection.bit(agent);
        }
    }
    if (index != 1) {
        diagnostic.phase = .protocol_inventory;
        if (driverFile(bs, h)) |id| {
            try out.image(@intCast(index), id);
            if (id.eql(coreeg2_file) and core.agents & CoreSelection.bit(index) != 0)
                core.matches |= CoreSelection.bit(index);
        }
    }
}

fn writeGops(bs: *Services, handles: *Handles, aperture: u64, out: *Encoder, diagnostic: *Diagnostic) !usize {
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
        try out.gop(@intCast(index), mode.frame_buffer_base, @intCast(mode.frame_buffer_size), @intCast(info.pixels_per_scan_line), console);
    }
    return matched;
}

fn capture(bs: *Services, out: *Encoder, diagnostic: *Diagnostic) !void {
    const h = (try controller(bs, diagnostic)) orelse {
        diagnostic.phase = .receipt;
        try out.writer.writeByte(@intFromEnum(Record.absent));
        return;
    };
    diagnostic.phase = .pci_open;
    const pci = try open(Pci, bs, h, diagnostic);
    diagnostic.phase = .pci_aperture;
    const bar = try pci.read(0x18, diagnostic);
    const aperture = (@as(u64, try pci.read(0x1c, diagnostic)) << 32) | (bar & 0xfffffff0);
    if (bar & 7 != 4 or aperture == 0 or aperture & 0xfffffff != 0 or (try pci.read(4, diagnostic)) & 2 == 0)
        return diagnostic.fail(.invalid_field);
    try out.inventory(aperture);
    var handles: Handles = .{};
    _ = try handles.add(h, diagnostic);
    const gops = try writeGops(bs, &handles, aperture, out, diagnostic);
    var core: CoreSelection = .{};
    var index: usize = 1;
    while (index <= handles.count) : (index += 1) try writeProtocols(bs, &handles, index, out, &core, diagnostic);
    diagnostic.phase = .receipt;
    const binding = core.record(bs, &handles);
    const exit_modules = observeExitModules(bs);
    try out.coreeg2(binding);
    try out.panel(if (binding == .observed) panelSnapshot(pci, gops) else .precondition);
    try out.exitModules(exit_modules);
    try out.complete(@intCast(handles.count), @intCast(gops));
}

pub fn receipt(bs: *Services) !void {
    return writeReceipt(bs, capture);
}

pub fn writeReceipt(bs: *Services, comptime collect: anytype) !void {
    const image = try get(efi.protocol.LoadedImage, bs, efi.handle);
    const fs = try get(efi.protocol.SimpleFileSystem, bs, image.device_handle orelse return error.NoDevice);
    const root = try fs.openVolume();
    defer root.close() catch {};
    const path = std.unicode.utf8ToUtf16LeStringLiteral("\\HSW-EFI.LOG");
    const file = try root.open(path, .read_write, .{});
    defer file.close() catch {};

    const prefix = "SRVROS-HSW-EFI-V6 ";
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
    const body_start = header_size + @sizeOf(u16);
    const body_end = output.len - @sizeOf(u32);
    var writer = std.Io.Writer.fixed(output[body_start..body_end]);
    var encoder: Encoder = .{ .writer = &writer };
    var diagnostic: Diagnostic = .{};
    collect(bs, &encoder, &diagnostic) catch {
        @memset(output[body_start..], 0);
        writer = std.Io.Writer.fixed(output[body_start..body_end]);
        try writer.writeAll(&.{
            @intFromEnum(Record.unavailable), @intFromEnum(diagnostic.phase), @intFromEnum(diagnostic.code),
        });
        try writer.writeInt(u64, @intFromEnum(diagnostic.status), .little);
    };
    std.mem.writeInt(u16, output[header_size..][0..@sizeOf(u16)], @intCast(writer.end), .little);
    const end = body_start + writer.end;
    const checksum = std.hash.Crc32.hash(output[header_size..end]);
    std.mem.writeInt(u32, output[end..][0..@sizeOf(u32)], checksum, .little);

    try file.setPosition(0);
    if (try file.write(&output) != output.len) return error.ShortWrite;
    try file.flush();
}

pub fn main() Status {
    receipt(efi.system_table.boot_services orelse return .unsupported) catch return .device_error;
    return .success;
}
