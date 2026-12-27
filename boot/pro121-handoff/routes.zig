// Pre-Limine only. Never invoke GOP methods, DriverBinding, or Apple protocols.
// Firmware pointers are compared locally. Only boot-local indices and IDs leave.
const std = @import("std");
const efi = std.os.uefi;
const Services = efi.tables.BootServices;
const Handle = efi.Handle;
const Entry = efi.tables.ProtocolInformationEntry;
const DP = efi.protocol.DevicePath;
const Gop = efi.protocol.GraphicsOutput;
const Loaded = efi.protocol.LoadedImage;
const firmware = @import("firmware.zig");
const media = @import("storage_clients.zig");
const panel = @import("panel.zig");
const path_report = @hasDecl(@import("root"), "grub_report");
const files = @import("file_paths.zig");
const providers = @hasDecl(@import("root"), "provider_survey");
fn guid(a: u32, b: u16, c: u16, d: [8]u8) efi.Guid {
    return .{ .time_low = a, .time_mid = b, .time_high_and_version = c, .clock_seq_high_and_reserved = d[0], .clock_seq_low = d[1], .node = d[2..8].* };
}
const makeGuid = guid;
const DriverBinding = extern struct {
    supported: usize,
    start: usize,
    stop: usize,
    version: u32,
    image: Handle,
    binding: Handle,
    pub const guid align(8) = makeGuid(0x18a031ab, 0xb443, 0x4d1a, .{ 0xa5, 0xc0, 0x0c, 0x09, 0x26, 0x1e, 0x9f, 0x71 });
};
// Same Apple EG2 identifier as boot/air-handoff. Query only the open database.
const eg2 align(8) = guid(0x53cfeb0d, 0x9b9e, 0x4d0a, .{ 0x90, 0xb6, 0x02, 0x4a, 0x79, 0x90, 0x6a, 0x58 });
const Device = extern struct { rid: u32, id: u32, class_rev: u32, drivers: u32 = 0 };
const Output = extern struct {
    flags: u32 = 0,
    nodes: u32 = 0,
    last_pci: u32 = 0,
    adr: u32 = 0,
    path_rid: u32 = 0,
    handle_rid: u32 = 0,
    entries: u32 = 0,
    modes: u32 = 0,
    managers: u32 = 0,
    methods: [3]u32 = @splat(0),
};
const Image = extern struct { flags: u32 = 0, version: u32 = 0, file: [4]u32 = @splat(0) };
const Edge = extern struct { out: u32, kind: u32, rid: u32, image: u32, mode: u32 };
const Wake = extern struct { command: u32, request: u32, ack: u32, passes: u32 };
const Routes = extern struct {
    magic: u32,
    images: u32,
    edges: u32,
    loaded: u32,
    devices: [128]Device,
    outputs: [4]Output,
    image: [16]Image,
    links: [48]Edge,
    stage: u32 = 0,
    item: u32 = 0,
    reason: u32 = 0,
    id_errors: [4]u32 = @splat(0),
    panel_report: panel.Report = .{},
    exit_profile: firmware.Report = .{},
    wake: Wake = std.mem.zeroes(Wake),
    platform: firmware.Platform = .{},
    clients: media.Report = .{},
};
comptime {
    if (@sizeOf(Routes) != 3844) @compileError("EFI routes ABI");
}
var data: Routes = undefined;
var platform_scanned = false;
var storage_scanned = false;

// Called only by the relay after both full surveys and before the
// bootloader starts. The exit notification only copies the saved words.
fn wakeSample(device: anytype) !Wake {
    const command = (try device.cfg(4)) & 0xffff;
    if (command != 7) return error.Decode;
    const request = try device.word(0xa188);
    const ack = try device.word(0x130044);
    if (request == 0xffffffff or ack == 0xffffffff or (try device.cfg(4)) & 0xffff != command)
        return error.WakeRead;
    return .{ .command = command, .request = request, .ack = ack, .passes = 1 };
}

fn stableWake(device: anytype) !Wake {
    var a = try wakeSample(device);
    if (!std.meta.eql(a, try wakeSample(device))) return error.WakeDrift;
    a.passes = 2;
    return a;
}

pub fn captureWake(device: anytype) !void {
    step = "GPU wake readback";
    if (data.magic != 0x36564f50 or data.stage != 0 or data.exit_profile.passes != 2) return error.MissingProfile;
    data.wake = try stableWake(device);
    if (!platform_scanned) return error.MissingPlatformSurvey;
    if (!storage_scanned) return error.StorageMissing;
    if (data.clients.passes != 2) return error.MissingMedia;
    data.magic = 0x41564f50;
}

test "passive wake samples reject failed, unstable and disabled reads" {
    const Fake = struct {
        reads: usize = 0,
        fail: usize = 0,
        change: usize = 0,
        cmd: u32 = 7,
        pub fn cfg(self: *@This(), off: u32) !u32 {
            if (off != 4) return error.Foreign;
            return self.cmd;
        }
        pub fn word(self: *@This(), off: u64) !u32 {
            self.reads += 1;
            if (off != (if (self.reads % 2 == 1) @as(u64, 0xa188) else 0x130044)) return error.Foreign;
            if (self.reads == self.fail) return 0xffffffff;
            if (self.reads == self.change) return 1;
            return if (off == 0xa188) 0x10000 else 0;
        }
    };
    var good = Fake{};
    const a = try stableWake(&good);
    try std.testing.expect(a.request == 65536 and a.ack == 0 and a.passes == 2);
    for (1..5) |i| {
        var failed = Fake{ .fail = i };
        try std.testing.expectError(error.WakeRead, stableWake(&failed));
        var changed = Fake{ .change = i };
        try std.testing.expectError(error.WakeDrift, stableWake(&changed));
    }
    var disabled = Fake{ .cmd = 5 };
    try std.testing.expectError(error.Decode, stableWake(&disabled));
    try std.testing.expectEqual(0, disabled.reads);
}
pub var step: []const u8 = "PCI inventory";
var phase: u32 = 0;
var index_in_phase: u32 = 0;
fn mark(stage: u32, item: usize, name: []const u8) void {
    step = name;
    phase = stage;
    index_in_phase = @intCast(item);
}

// Only optional metadata lookup failures qualify for a PCI-only receipt.
// Never downgrade a drift, duplicate, privileged operation, release failure,
// invalid client snapshot or resource error. Discard every partial link.
pub fn decline(err: anyerror) bool {
    const reason: u32 = switch (err) {
        error.NoImages, error.Image => 1,
        error.ImageOverflow => 2,
        error.PathLimit, error.PathSize, error.End, error.PciNode, error.AdrNode => 3,
        error.Binding => 4,
        error.ImageLimit, error.EdgeLimit => 5,
        error.AccessDenied => 6,
        error.Information => 7,
        error.Gop => 8,
        else => return false,
    };
    if (phase == 0 or phase > 6) return false;
    data.loaded = 0;
    data.images = 0;
    data.edges = 0;
    @memset(std.mem.asBytes(&data.outputs), 0);
    @memset(std.mem.asBytes(&data.image), 0);
    @memset(std.mem.asBytes(&data.links), 0);
    data.stage = phase;
    data.item = index_in_phase;
    data.reason = reason;
    return true;
}
pub fn reset() void {
    platform_scanned = false;
    storage_scanned = false;
    difference = "";
    mark(0, 0, "PCI inventory");
    data = std.mem.zeroes(Routes);
    data.magic = if (path_report) 0x36564f50 else if (providers) 0x31564f50 else 0x32524750;
    refs = @splat(null);
}
// Distinct tag: the kernel must never interpret a deliberately omitted
// attribution as a successful lookup or as an attempted lookup failure.
pub fn pciOnly() void {
    data.magic = 0x31494350; // PCI1
}
// Preserve the outcome of the existing read. An all-ones value on
// success and an EFI read failure are different negative observations.
pub fn idReadFailed(index: usize) void {
    if (providers) data.id_errors[index / 32] |= @as(u32, 1) << @intCast(index % 32);
}
pub fn inventory(i: usize, rid: u16, id: u32, cr: u32) void {
    data.devices[i] = .{ .rid = rid, .id = id, .class_rev = cr };
}
pub fn publish(dst: []u8) void {
    @memcpy(dst[0..@sizeOf(Routes)], std.mem.asBytes(&data));
}

// Copy a bounded, single-instance path, excluding its end node. No raw
// path, serial number, file name or controller pointer is logged.
const Path = struct {
    bytes: [1024]u8 = undefined,
    len: usize = 0,
    nodes: u32 = 0,
    pci: u32 = 0,
    adr: ?u32 = null,
    file: [4]u32 = @splat(0),
    fn parse(self: *Path, raw: [*]const u8) !void {
        self.* = .{};
        for (0..64) |_| {
            if (self.len > self.bytes.len - 4) return error.PathLimit;
            const p = raw + self.len;
            const size = std.mem.readInt(u16, p[2..4], .little);
            if (size < 4 or size > self.bytes.len - self.len) return error.PathSize;
            if (p[0] == 0x7f) {
                if (p[1] != 255 or size != 4) return error.End;
                return;
            }
            if (p[0] == 1 and p[1] == 1) {
                if (size != 6 or p[4] > 7 or p[5] > 31) return error.PciNode;
                self.pci = 1 + (@as(u32, p[5]) << 3) + p[4];
            }
            if (p[0] == 2 and p[1] == 3) {
                if (size < 8 or size % 4 != 0) return error.AdrNode;
                self.adr = std.mem.readInt(u32, p[4..8], .little);
            }
            if (p[0] == 4 and p[1] == 6 and size == 20) @memcpy(std.mem.asBytes(&self.file), p[4..20]);
            @memcpy(self.bytes[self.len..][0..size], p[0..size]);
            self.len += size;
            self.nodes += 1;
        }
        return error.PathLimit;
    }
    fn read(self: *Path, bs: *Services, h: Handle) !bool {
        self.* = .{};
        const path = (try bs.openProtocol(DP, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return false;
        const result = self.parse(@ptrCast(path));
        bs.closeProtocol(h, DP, efi.handle, null) catch return error.ReleaseFailed;
        try result;
        return self.len != 0;
    }
};
var paths: [128]Path = undefined;
var output_path: Path = .{};
var file_path: Path = .{};
// Only consider the reviewed PE size or its page-rounded extent.
// Do not inspect unreferenced paths on any other profile.
const platform_guid = guid(0xde23acee, 0xcf55, 0x4fb6, .{ 0xaa, 0x77, 0x98, 0x4a, 0xb5, 0x3d, 0xe8, 0x11 });
fn platformFile(p: *Loaded) [4]u32 {
    if (!@hasDecl(@import("root"), "wake_survey") or @hasDecl(@import("root"), "panel_fixture") or
        !firmware.platformSize(p.image_size)) return @splat(0);
    return files.relative(p).file;
}

const Range = struct { h: Handle, base: usize, size: u64, file: [4]u32 };
var ranges: [512]Range = undefined;
var refs: [16]?Handle = @splat(null);

fn fileId(p: *Loaded) [4]u32 {
    // Memory-loaded images may have no file path. Never export its bytes.
    const path: *const ?*DP = @ptrCast(&p.file_path);
    const node = path.* orelse return @splat(0);
    file_path.parse(@ptrCast(node)) catch return @splat(0);
    return file_path.file;
}

// The provider-only profile examines file paths only for referenced images.
// Ranges and the loaded handle list must still match the original census.
fn providerFiles(bs: *Services, comptime get: anytype, comptime compare: anytype) !void {
    mark(1, 0, "provider list");
    const list = (try bs.locateHandleBuffer(.{ .by_protocol = &Loaded.guid })) orelse return error.Recheck;
    defer bs.freePool(@ptrCast(list.ptr)) catch {};
    if (list.len != data.loaded) return error.Drift;
    for (list, 0..) |h, i| {
        const r = ranges[i];
        if (h != r.h) return error.Drift;
        for (refs[0..data.images], 0..) |ref, j| {
            if (ref != h) continue;
            mark(1, i + 1, "provider file");
            const p = (try bs.openProtocol(Loaded, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.Recheck;
            const same = r.base == @intFromPtr(p.image_base) and r.size == p.image_size;
            const relative = if (path_report and same) files.relative(p) else null;
            if (!path_report and same) data.image[j].file = fileId(p);
            bs.closeProtocol(h, Loaded, efi.handle, null) catch return error.ReleaseFailed;
            if (!same) return error.Drift;
            if (path_report) {
                mark(1, j + 1, "loaded image path");
                const full = try files.full(bs, h, get, compare, &entries, &post);
                try files.merge(&data.image[j], relative.?, full);
            }
        }
    }
}

fn loadImages(bs: *Services) !void {
    const list = (try bs.locateHandleBuffer(.{ .by_protocol = &Loaded.guid })) orelse return error.NoImages;
    defer bs.freePool(@ptrCast(list.ptr)) catch {};
    if (list.len == 0 or list.len > ranges.len) return error.Limit;
    for (list, 0..) |h, i| {
        mark(1, i + 1, "loaded image");
        for (list[0..i]) |old| if (h == old) return error.Duplicate;
        const p = (try bs.openProtocol(Loaded, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.Image;
        const base = @intFromPtr(p.image_base);
        const size = p.image_size;
        const file = if (providers) platformFile(p) else fileId(p);
        bs.closeProtocol(h, Loaded, efi.handle, null) catch return error.ReleaseFailed;
        if (size > std.math.maxInt(usize) - base) return error.ImageOverflow;
        ranges[i] = .{ .h = h, .base = base, .size = size, .file = file };
    }
    data.loaded = @intCast(list.len);
}
fn identify(h: Handle) !u32 {
    for (refs[0..data.images], 0..) |v, i| if (v == h) return @intCast(i + 1);
    if (data.images >= refs.len) return error.ImageLimit;
    refs[data.images] = h;
    const img = &data.image[data.images];
    for (ranges[0..data.loaded]) |r| {
        if (r.h == h) {
            img.flags |= 1;
            if (!providers) img.file = r.file;
        }
    }
    data.images += 1;
    return data.images;
}
fn method(ptr: usize) !u32 {
    var owner: ?Handle = null;
    for (ranges[0..data.loaded]) |r| {
        if (r.base != 0 and ptr >= r.base and ptr - r.base < r.size) {
            if (owner != null) return 0; // No unique image.
            owner = r.h;
        }
    }
    return if (owner) |h| try identify(h) else 0;
}
fn agent(bs: *Services, h: Handle) !u32 {
    const binding = (try bs.openProtocol(DriverBinding, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return identify(h);
    const match = binding.binding == h;
    const version = binding.version;
    const image = binding.image;
    bs.closeProtocol(h, DriverBinding, efi.handle, null) catch return error.ReleaseFailed;
    if (!match) return error.Binding;
    const n = try identify(image);
    const ref = &data.image[n - 1];
    if (ref.flags & 2 != 0 and ref.version != version) ref.flags |= 4;
    ref.flags |= 2;
    ref.version = version;
    return n;
}

fn edge(bs: *Services, e: Entry, out: u32, kind: u32, rid: u32) !void {
    if (data.edges == data.links.len) return error.EdgeLimit;
    data.links[data.edges] = .{ .out = out, .kind = kind, .rid = rid, .image = try agent(bs, e.agent_handle orelse return error.Agent), .mode = @intFromEnum(e.attributes) };
    data.edges += 1;
}
fn managing(e: Entry) bool {
    return @intFromEnum(e.attributes) & 56 != 0;
}
fn outputIndex(outputs: []const Handle, h: ?Handle) u32 {
    for (outputs, 0..) |v, i| if (v == h) return @intCast(i + 1);
    return 0;
}
fn matchPath(o: *Output, child: *const Path, devices: anytype) void {
    var best: usize = 0;
    for (devices, 0..) |s, i| {
        const p = &paths[i];
        if (p.len == 0 or p.len < best or p.len > child.len or !std.mem.startsWith(u8, child.bytes[0..child.len], p.bytes[0..p.len])) continue;
        o.path_rid = if (best == p.len) 65537 else 1 + @as(u32, s.rid);
        best = p.len;
    }
    if (best != 0 and best == child.len) o.flags |= 16;
}
var entries: [128]Entry = undefined;
var post: [128]Entry = undefined;
var difference_buffer: [160]u8 = undefined;
pub var difference: []const u8 = "";
pub fn describeDrift(before: []const Entry, after: []const Entry, status: []const u8) void {
    difference = @import("gop_difference.zig").describe(&difference_buffer, before, after, efi.handle, status);
}

// GET_PROTOCOL permits a null agent and requires no CloseProtocol.
// A close on our image handle could delete the pre-existing record.
pub fn borrowGop(bs: *Services, h: Handle) !*Gop {
    return (try bs.openProtocol(Gop, h, .{ .get_protocol = .{} })) orelse error.Gop;
}
const Surface = struct { methods: [3]usize, base: u64, size: u64 };
var observed: [4]Surface = undefined;

fn confirmOutput(bs: *Services, h: Handle, index: u32) !void {
    const g = try borrowGop(bs, h);
    const mode: *const ?*Gop.Mode = @ptrCast(&g.mode);
    const m = mode.* orelse return error.NoMode;
    const sample = Surface{ .methods = .{ @intFromPtr(g._query_mode), @intFromPtr(g._set_mode), @intFromPtr(g._blt) }, .base = m.frame_buffer_base, .size = m.frame_buffer_size };
    if (!std.meta.eql(observed[index - 1], sample)) return error.SurfaceChanged;
}

fn loadedIndex(h: Handle) !u32 {
    for (ranges[0..data.loaded]) |r| if (r.h == h and r.base != 0 and r.size != 0) return identify(h);
    return error.UnloadedAgent;
}

fn platformSurvey(bs: *Services) !firmware.Platform {
    var selected: ?Range = null;
    for (ranges[0..data.loaded]) |r| {
        if (!std.mem.eql(u8, std.mem.asBytes(&r.file), std.mem.asBytes(&platform_guid))) continue;
        if (selected != null) return error.DuplicatePlatform;
        selected = r;
    }
    const found = selected orelse return .{};
    for (ranges[0..data.loaded]) |r| {
        if (r.h != found.h and r.size != 0 and found.base < r.base + r.size and r.base < found.base + found.size)
            return error.OverlappingImages;
    }
    const p = (try bs.openProtocol(Loaded, found.h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.PlatformImage;
    const same = @intFromPtr(p.image_base) == found.base and p.image_size == found.size and std.meta.eql(platformFile(p), found.file);
    const result = if (same) firmware.platformCapture(bs, found.base, found.size) else error.PlatformImage;
    bs.closeProtocol(found.h, Loaded, efi.handle, null) catch return error.ReleaseFailed;
    return result;
}

fn imageRange(i: u32) !Range {
    const h = refs[i - 1] orelse return error.NoImage;
    for (ranges[0..data.loaded]) |r| if (r.h == h) return r;
    return error.UnloadedAgent;
}

// Only the diagnostic wake relay inspects the AHCI driver's association.
// Never call binding methods, read controller MMIO, or follow DMA pointers.
const StorageObservation = struct {
    image: Image,
    owner: Handle,
    controller: Handle,
    methods: [3]usize,
};
const ahci_file = guid(0x95af7e4d, 0xc45d, 0x47ff, .{ 0xae, 0xb2, 0xd9, 0xbc, 0x13, 0x46, 0x6b, 0x3f });

fn checkStorageImage(image: Image, offsets: [3]usize) !void {
    if (std.meta.eql(image.file, [_]u32{0} ** 4)) return error.StorageFile;
    if (std.mem.eql(u8, std.mem.asBytes(&image.file), std.mem.asBytes(&ahci_file))) {
        if (image.version != 0xfffffff0 or !std.meta.eql(offsets, [3]usize{ 0xaa8, 0xbd3, 0x1613 }))
            return error.StorageMismatch;
    }
}

fn storageObservation(bs: *Services, h: Handle, comptime get: anytype, comptime compare: anytype) !StorageObservation {
    const ptr = (try bs.openProtocol(DriverBinding, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.StorageBinding;
    const binding = ptr.*;
    bs.closeProtocol(h, DriverBinding, efi.handle, null) catch return error.ReleaseFailed;
    if (binding.binding != h) return error.StorageBinding;
    const idx = try identify(binding.image);
    const r = try imageRange(idx);
    const methods = [3]usize{ binding.supported, binding.start, binding.stop };
    var offsets: [3]usize = undefined;
    for (methods, 0..) |address, i| {
        if (address == 0 or try method(address) != idx) return error.StorageMethod;
        offsets[i] = address - r.base;
    }
    const p = (try bs.openProtocol(Loaded, r.h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.StorageImage;
    const same = @intFromPtr(p.image_base) == r.base and p.image_size == r.size;
    const relative = if (same) files.relative(p) else null;
    bs.closeProtocol(r.h, Loaded, efi.handle, null) catch return error.ReleaseFailed;
    if (!same) return error.StorageImage;
    const full = try files.full(bs, r.h, get, compare, &entries, &post);
    var image = Image{ .flags = 3, .version = binding.version };
    try files.merge(&image, relative.?, full);
    try checkStorageImage(image, offsets);
    return .{ .image = image, .owner = binding.image, .controller = h, .methods = methods };
}

pub fn storageSurvey(bs: *Services, devices: anytype, comptime clients: anytype, comptime get: anytype, comptime compare: anytype, scratch: anytype, comptime mediaCompare: anytype) !void {
    @import("provider_progress.zig").show("05d  Checking SSD driver identity");
    step = "SSD PCI driver";
    const vm = @hasDecl(@import("root"), "panel_fixture");
    const rid = if (vm) 0xfa else 0x400;
    for (devices, 0..) |s, i| {
        if (s.rid != rid) continue;
        const d = data.devices[i];
        if (d.id != (if (vm) @as(u32, 0x29228086) else @as(u32, 0xa801144d)) or
            d.class_rev != (if (vm) @as(u32, 0x01060102) else @as(u32, 0x01060101)) or d.drivers != 1)
            return error.StorageController;
        for (clients(s)) |e| {
            if (e.attributes != .by_driver and e.attributes != .by_driver_exclusive) continue;
            if (e.controller_handle != s.handle or data.edges >= data.links.len) return error.StorageOwner;
            const h = e.agent_handle orelse return error.NoAgent;
            const previous = data.images;
            const first = try storageObservation(bs, h, get, compare);
            const second = try storageObservation(bs, h, get, compare);
            if (!std.meta.eql(first, second) or data.images != previous + 1 or refs[previous] != first.owner)
                return error.StorageDrift;
            data.image[previous] = first.image;
            data.links[data.edges] = .{ .out = 0, .kind = 1, .rid = rid + 1, .image = data.images, .mode = @intFromEnum(e.attributes) };
            data.edges += 1;
            step = "SSD media clients";
            @import("provider_progress.zig").show("05e  Checking SSD client paths");
            data.clients = try media.capture(bs, s.handle, scratch, get, mediaCompare);
            if (@hasDecl(@import("root"), "policy_controller"))
                @import("root").policy_controller = s.handle;
            storage_scanned = true;
            return;
        }
    }
    return error.StorageMissing;
}

test "AHCI file requires exact binding version and three method offsets" {
    var image = Image{ .flags = 3, .version = 0xfffffff0, .file = @bitCast(ahci_file) };
    const offsets = [3]usize{ 0xaa8, 0xbd3, 0x1613 };
    try checkStorageImage(image, offsets);
    for (0..3) |i| {
        var other = offsets;
        other[i] += 1;
        try std.testing.expectError(error.StorageMismatch, checkStorageImage(image, other));
    }
    image.version -= 1;
    try std.testing.expectError(error.StorageMismatch, checkStorageImage(image, offsets));
    image.file = @splat(0);
    try std.testing.expectError(error.StorageFile, checkStorageImage(image, offsets));
}

fn panelSurvey(bs: *Services, devices: anytype, outputs: []const Handle, comptime get: anytype, comptime compare: anytype) !void {
    step = "panel providers";
    if (outputs.len != 2) return error.OutputCount;
    var gpu: ?Handle = null;
    for (devices) |s| if (s.rid == 16) {
        gpu = s.handle;
    };
    var r: panel.Report = .{};
    for (data.links[0..data.edges]) |l| {
        if (l.kind == 1 and l.rid == 17 and l.mode & 16 != 0) {
            if (r.gpu != 0 or l.mode != 16) return error.PciOwner;
            r.gpu = l.image;
        }
    }
    if (r.gpu == 0) return error.NoPciOwner;
    for (data.outputs[0..2], 1..) |o, i| {
        if (o.flags & 1 != 0) continue;
        if (r.output != 0 or o.methods[0] == 0 or o.methods[0] != o.methods[1] or o.methods[0] != o.methods[2]) return error.NoPanelProvider;
        r.core = o.methods[0];
        r.output = @intCast(i);
    }
    if (r.output == 0) return error.NoActiveOutput;
    if (!@hasDecl(@import("root"), "panel_fixture")) {
        const broadwell = guid(0x0cb4e51b, 0xa3ca, 0x4afe, .{ 0xb5, 0xb6, 0xcb, 0x38, 0x7e, 0xd1, 0xae, 0xe3 });
        const core = guid(0x4ddeafa4, 0xf480, 0x4b9d, .{ 0x88, 0x9b, 0x1e, 0x3a, 0xe6, 0x60, 0x5b, 0xd6 });
        if (data.image[r.gpu - 1].flags & 7 != 3 or !std.mem.eql(u8, std.mem.asBytes(&data.image[r.gpu - 1].file), std.mem.asBytes(&broadwell))) return error.WrongPciDriver;
        if (!std.mem.eql(u8, std.mem.asBytes(&data.image[r.core - 1].file), std.mem.asBytes(&core))) return error.WrongGopProvider;
        if (data.outputs[0].flags & 4 == 0 or data.outputs[1].flags & 4 == 0 or observed[0].size != observed[1].size) return error.WrongSurface;
    }
    const previous = data.images;
    data.panel_report = try panel.capture(bs, gpu orelse return error.NoGpu, outputs[r.output - 1], refs[r.core - 1] orelse return error.NoImage, &eg2, DriverBinding, get, compare, &step, r, confirmOutput, loadedIndex);
    @import("provider_progress.zig").show("05c  Graphics exit profile");
    if (@hasDecl(@import("root"), "panel_fixture")) {
        data.exit_profile = .{ .platform = 0x162b0002, .panel_gate = 1, .aux_gate = 1, .event_set = 1, .stops = 3, .passes = 2 };
    } else {
        step = "exit bindings";
        const link = data.panel_report.link;
        if (link.driver_image != r.core or link.child_image != r.gpu or link.same_private != 0 or link.same_child != 0 or
            link.child_binding != 1 or link.output_child != 1 or link.output_same_agent != 1 or data.panel_report.same_agent != 0)
            return error.BindingDrift;
        data.exit_profile = try firmware.capture(bs, try imageRange(r.core), try imageRange(r.gpu), panel.privateAgent(), panel.connectorAgent(), &step);
    }
    if (@hasDecl(@import("root"), "wake_survey")) {
        step = "platform driver";
        data.platform = if (@hasDecl(@import("root"), "panel_fixture"))
            .{ .matched = 1, .slot = 1, .bar = 1, .passes = 2 }
        else
            try platformSurvey(bs);
        platform_scanned = true;
    }
    if (previous != data.images) {
        const images = data.image;
        for (data.image[0..previous]) |*image| image.flags &= 7;
        try providerFiles(bs, get, compare);
        for (images[0..previous], data.image[0..previous]) |a, b| if (!std.meta.eql(a, b)) return error.ProviderDrift;
    }
}

fn inspectGop(bs: *Services, h: Handle, o: *Output, borrow: bool, index: usize) !void {
    const g = if (borrow) try borrowGop(bs, h) else (try bs.openProtocol(Gop, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.Gop;
    const ptrs = [_]usize{ @intFromPtr(g._query_mode), @intFromPtr(g._set_mode), @intFromPtr(g._blt) };
    const mode: *const ?*Gop.Mode = @ptrCast(&g.mode);
    if (mode.*) |m| {
        if (path_report) observed[index] = .{ .methods = ptrs, .base = m.frame_buffer_base, .size = m.frame_buffer_size };
        if (m.frame_buffer_base == 0xb0000000 and m.frame_buffer_size >= 2560 * 1600 * 4) o.flags |= 4;
        if (m.frame_buffer_size > 0) o.flags |= 32;
    }
    if (!borrow) bs.closeProtocol(h, Gop, efi.handle, null) catch return error.ReleaseFailed;
    for (ptrs, 0..) |ptr, i| o.methods[i] = try method(ptr);
}

// Relation kind 1 is PCI I/O, 2 is GOP consumption, 3 is Apple EG2,
// 4 is DevicePath consumption. Zero output means controller scope.
// Encoded RIDs are one-based so that 00:00.0 is distinct from unknown.
pub fn trace(bs: *Services, devices: anytype, outputs: []const Handle, comptime clients: anytype, comptime get: anytype, comptime compare: anytype, comptime Audit: type) !void {
    if (outputs.len == 0 or outputs.len > data.outputs.len) return error.OutputLimit;
    const progress = @import("provider_progress.zig");
    if (Audit != void) try Audit.verify(bs, outputs, "post-PCI");
    progress.show("02  Enumerating loaded images");
    mark(1, 0, "image list");
    try loadImages(bs);
    if (!providers) {
        for (devices, 0..) |s, i| {
            mark(2, i + 1, "PCI device path");
            _ = try paths[i].read(bs, s.handle);
        }
    }
    for (outputs, 0..) |h, i| {
        for (outputs[0..i]) |other| if (h == other) return error.Duplicate;
        progress.output(i);
        mark(3, i + 1, "graphics output");
        const o = &data.outputs[i];
        const index: u32 = @intCast(i + 1);
        if (h == efi.system_table.console_out_handle) o.flags |= 1;
        for (devices) |s| if (h == s.handle) {
            o.handle_rid = 1 + @as(u32, s.rid);
        };
        const n = try get(bs, h, &Gop.guid, &entries);
        const borrow = Audit != void and try Audit.check(h, entries[0..n], "pre-GOP");
        const inspection = inspectGop(bs, h, o, borrow, i);
        // Uncertain release must never be hidden by a second failure.
        if (inspection) |_| {} else |err| if (err == error.ReleaseFailed) return err;
        const m = get(bs, h, &Gop.guid, &post) catch return error.Recheck;
        if (@hasDecl(@import("root"), "simulate_gop_drift") and i == 0 and m != 0) {
            // Disposable VM only. Change a private copy, never firmware.
            post[0].open_count += 1;
        }
        const compareOutput = if (Audit != void) Audit.checkedCounts else compare;
        const stats = compareOutput(entries[0..n], post[0..m], efi.handle) catch |err| {
            if (@hasDecl(@import("root"), "grub_report") and err == error.Drift) {
                const status = if (inspection) |_| "ok" else |failure| @errorName(failure);
                describeDrift(entries[0..n], post[0..m], status);
            }
            return err;
        };
        try inspection;
        o.entries = stats.entries;
        o.modes = stats.modes;
        for (entries[0..n]) |e| {
            if (!managing(e)) continue;
            o.managers += 1;
            try edge(bs, e, index, 2, 0);
        }
        if (providers) continue;
        mark(4, i + 1, "output path");
        if (@hasDecl(@import("root"), "simulate_path_failure") and i == 0) return error.End;
        if (try output_path.read(bs, h)) {
            o.flags |= 2;
            o.nodes = output_path.nodes;
            o.last_pci = output_path.pci;
            if (output_path.adr) |a| {
                o.flags |= 8;
                o.adr = a;
            }
            matchPath(o, &output_path, devices);
            const count = try get(bs, h, &DP.guid, &entries);
            const after = get(bs, h, &DP.guid, &post) catch return error.Recheck;
            _ = try compare(entries[0..count], post[0..after], efi.handle);
            for (entries[0..count]) |e| if (managing(e)) try edge(bs, e, index, 4, 0);
        }
    }
    progress.show("04  PCI driver bindings");
    for (devices, 0..) |s, i| {
        mark(5, i + 1, "PCI binding");
        const rid = 1 + @as(u32, s.rid);
        var relevant = s.rid == 16 or s.rid == 24 or s.rid == 216;
        for (data.outputs[0..outputs.len]) |o| {
            if (o.handle_rid == rid or o.path_rid == rid) relevant = true;
        }
        for (clients(s)) |e| {
            if (!managing(e)) continue;
            const child = if (e.attributes == .by_child_controller) outputIndex(outputs, e.controller_handle) else 0;
            if (child != 0 or (relevant and e.attributes != .by_child_controller)) try edge(bs, e, child, 1, rid);
        }
    }
    if (providers) {
        progress.show("05  Reading provider file IDs");
        try providerFiles(bs, get, compare);
        if (path_report) try panelSurvey(bs, devices, outputs, get, compare);
        return;
    }
    mark(6, 0, "EG2");
    if (try bs.locateHandleBuffer(.{ .by_protocol = &eg2 })) |handles| {
        defer bs.freePool(@ptrCast(handles.ptr)) catch {};
        if (handles.len > 16) return error.Limit;
        for (handles, 0..) |h, i| {
            mark(6, i + 1, "EG2 binding");
            var rid: u32 = 0;
            for (devices) |s| if (s.handle == h) {
                rid = 1 + @as(u32, s.rid);
            };
            const n = try get(bs, h, &eg2, &entries);
            const m = get(bs, h, &eg2, &post) catch return error.Recheck;
            _ = try compare(entries[0..n], post[0..m], efi.handle);
            for (entries[0..n]) |e| {
                if (!managing(e)) continue;
                const child = if (e.attributes == .by_child_controller) outputIndex(outputs, e.controller_handle) else 0;
                try edge(bs, e, child, 3, rid);
            }
        }
    }
}
pub fn countDriver(i: usize) void {
    data.devices[i].drivers += 1;
}
pub fn confirm(bs: *Services, outputs: []const Handle) !void {
    mark(0, 0, "output list recheck");
    const again = (try bs.locateHandleBuffer(.{ .by_protocol = &Gop.guid })) orelse return error.NoGop;
    defer bs.freePool(@ptrCast(again.ptr)) catch {};
    if (!std.mem.eql(Handle, outputs, again)) return error.Drift;
}

test "bounded paths, complete-node prefixes, missing and ambiguous parents" {
    const nodes = [_]u8{ 1, 1, 6, 0, 0, 2, 2, 3, 8, 0, 0x34, 0x12, 0, 0, 127, 255, 4, 0 };
    var child: Path = .{};
    try child.parse(&nodes);
    try std.testing.expect(child.pci == 17 and child.adr.? == 0x1234);
    const prefix = [_]u8{ 1, 1, 6, 0, 0, 2, 127, 255, 4, 0 };
    try paths[0].parse(&prefix);
    paths[1] = paths[0];
    const ds = [_]struct { rid: u16 }{ .{ .rid = 16 }, .{ .rid = 24 } };
    var o: Output = .{};
    matchPath(&o, &child, ds[0..1]);
    try std.testing.expect(o.path_rid == 17 and o.flags == 0);
    matchPath(&o, &child, &ds);
    try std.testing.expect(o.path_rid == 65537);
    paths[1] = child;
    matchPath(&o, &child, &ds);
    try std.testing.expect(o.path_rid == 25 and o.flags == 16);
    try std.testing.expectError(error.PathSize, child.parse(&.{ 1, 1, 0, 0 }));
    try std.testing.expectError(error.PciNode, child.parse(&.{ 1, 1, 6, 0, 8, 1 }));
    try std.testing.expectError(error.End, child.parse(&.{ 127, 1, 4, 0 }));
}
test "only unique loaded image ranges produce an owner" {
    reset();
    ranges[0] = .{ .h = @ptrFromInt(8), .base = 4096, .size = 512, .file = @splat(0) };
    ranges[1] = .{ .h = @ptrFromInt(16), .base = 4352, .size = 256, .file = @splat(0) };
    data.loaded = 2;
    try std.testing.expect(try method(4096) == 1);
    try std.testing.expect(try method(4351) == 1);
    try std.testing.expect(try method(4352) == 0);
    try std.testing.expect(try method(4608) == 0);
    try std.testing.expect(try method(4095) == 0);
}

test "PCI-only result erases partial claims and cannot hide unsafe failures" {
    reset();
    inventory(0, 16, 0x162b8086, 0);
    countDriver(0);
    mark(4, 1, "output path");
    data.images = 1;
    data.image[0].flags = 3;
    data.outputs[0].methods[0] = 1;
    data.loaded = 3;
    data.edges = 1;
    data.links[0].image = 1;
    inline for (.{ error.ReleaseFailed, error.Drift, error.Duplicate, error.NoAgent, error.Limit, error.OutOfResources, error.UnexpectedClient }) |err| try std.testing.expect(!decline(err));
    try std.testing.expect(decline(error.End));
    try std.testing.expect(data.devices[0].drivers == 1 and data.devices[0].rid == 16 and data.stage == 4 and data.item == 1 and data.reason == 3);
    try std.testing.expect(data.images == 0 and data.loaded == 0 and data.edges == 0);
    inline for (.{ "outputs", "links", "image" }) |field| try std.testing.expect(std.mem.allEqual(u8, std.mem.asBytes(&@field(data, field)), 0));
}

test {
    _ = @import("file_paths.zig");
    _ = @import("panel.zig");
    _ = @import("firmware.zig");
}
