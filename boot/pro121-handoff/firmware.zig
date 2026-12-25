// Pro12,1 BIOS 186.0.0.0.0 only. Static review in the machine record.
// Bound every access to a loaded boot-services image before examining
// its code. No firmware pointers or handles leave this file.
const std = @import("std");
const efi = std.os.uefi;
const Map = efi.tables.MemoryMapSlice;
const Descriptor = efi.tables.MemoryDescriptor;
const Hash = std.crypto.hash.sha2.Sha256;
const core_hash = "b44716297bd42185b64e3f470cbf0fa587bf18fd1ace4027a4096718f20e0528";
const gpu_hash = "9a633a4fc2d020409aa7473404b13992ad0310b9c9cc6c68afdf4dd2bfcb5f6a";
const core_size = 0xb860;
const gpu_size = 0xdb80;
var buffer: [131072]u8 align(8) = undefined;

pub const Report = extern struct {
    platform: u32 = 0,
    panel_gate: u32 = 0,
    aux_gate: u32 = 0,
    event_set: u32 = 0,
    suppressed: u32 = 0,
    stops: u32 = 0,
    passes: u32 = 0,
};
const Sample = struct { report: Report, event: u64 };

fn covered(map: Map, base: usize, size: usize) !void {
    if (base < 0x100000 or base & 4095 != 0 or base > 0x00007fffffffffff - size) return error.ImageExtent;
    if (map.info.descriptor_version != 1 or map.info.descriptor_size < @sizeOf(Descriptor) or
        map.info.descriptor_size % 8 != 0 or map.info.len > buffer.len / map.info.descriptor_size) return error.BadMap;
    var addr = base;
    while (addr < base + size) : (addr += 4096) {
        var found = false;
        var it = map.iterator();
        while (it.next()) |d| {
            if (d.physical_start & 4095 != 0) return error.BadMap;
            if (addr < d.physical_start or (addr - d.physical_start) / 4096 >= d.number_of_pages) continue;
            if (found or (d.type != .boot_services_code and d.type != .boot_services_data) or
                d.attribute.rp or d.attribute.memory_runtime) return error.UnsafeImagePage;
            found = true;
        }
        if (!found) return error.MissingImagePage;
    }
}

fn checkText(bytes: []const u8, comptime hex: []const u8) !void {
    var digest: [32]u8 = undefined;
    Hash.hash(bytes, &digest, .{});
    if (!std.mem.eql(u8, &std.fmt.bytesToHex(digest, .lower), hex)) return error.TextMismatch;
}

fn word(comptime T: type, image: []const u8, offset: usize) T {
    return @as(*align(1) const volatile T, @ptrCast(&image[offset])).*;
}

fn sample(core: []const u8, gpu: []const u8, private: usize, connector: usize) !Sample {
    const c = @intFromPtr(core.ptr);
    const g = @intFromPtr(gpu.ptr);
    if (private == 0 or connector == 0 or private == connector or
        word(u64, core, 0xb490) != c + 0x4a80 or word(u64, core, 0xb4c0) != c + 0x49d1 or
        word(u64, core, 0xb4a8) != private or word(u64, core, 0xb4d8) != connector or
        word(u64, gpu, 0xd8f8) != g + 0x1774) return error.StopBinding;
    const id = word(u32, gpu, 0xd928);
    // Mirror the bounded profile lookup at RVA 0x13ab. An unrecognised
    // cached ID cannot be substituted with an assumed default profile.
    var profile: usize = 0xc300;
    if (id != 0) {
        for (0..22) |i| {
            const row = 0xc3c0 + i * 0xa0;
            if (word(u32, gpu, row + 8) != id) continue;
            if (profile != 0xc300) return error.DuplicateProfile;
            profile = row;
        }
        if (profile == 0xc300) return error.UnknownProfile;
    }
    const panel = word(u8, gpu, profile + 0x19);
    const aux = word(u8, gpu, profile + 0x64);
    const flag = word(u8, gpu, 0xd979);
    if (panel > 1 or aux > 1 or (flag != 0 and flag != 10)) return error.UnexpectedFlag;
    const gates_ok = switch (id) {
        0, 0x162b0000 => panel == 1 and aux == 0,
        0x162b0002 => panel == 1 and aux == 1,
        0x162b0004, 0x162b0008 => panel == 0 and aux == 0,
        else => return error.UnknownProfile,
    };
    if (!gates_ok) return error.ProfileDrift;
    const event = word(u64, gpu, 0xd980);
    return .{ .report = .{ .platform = id, .panel_gate = panel, .aux_gate = aux, .event_set = @intFromBool(event != 0), .suppressed = @intFromBool(flag == 10), .stops = 3 }, .event = event };
}

fn agree(a: Sample, b: Sample) !Report {
    if (!std.meta.eql(a, b)) return error.FirmwareDrift;
    var report = a.report;
    report.passes = 2;
    return report;
}

pub fn capture(bs: *efi.tables.BootServices, core: anytype, gpu: anytype, private: usize, connector: usize, step: *[]const u8) !Report {
    step.* = "image extents";
    if (core.size < core_size or core.size > 0xc000 or gpu.size < gpu_size or gpu.size > 0xe000) return error.WrongImageSize;
    var samples: [2]Sample = undefined;
    for (&samples) |*s| {
        const map = try bs.getMemoryMap(&buffer);
        step.* = "CoreEG2 pages";
        try covered(map, core.base, core_size);
        step.* = "Broadwell pages";
        try covered(map, gpu.base, gpu_size);
        if (core.base < gpu.base + gpu_size and gpu.base < core.base + core_size) return error.OverlappingImages;
        const c = @as([*]const u8, @ptrFromInt(core.base))[0..core_size];
        const g = @as([*]const u8, @ptrFromInt(gpu.base))[0..gpu_size];
        step.* = "CoreEG2 code";
        try checkText(c[0x240..0xb120], core_hash);
        step.* = "Broadwell code";
        try checkText(g[0x240..0xc200], gpu_hash);
        step.* = "exit registration";
        s.* = try sample(c, g, private, connector);
    }
    return agree(samples[0], samples[1]);
}

fn put(image: []u8, offset: usize, value: u64) void {
    std.mem.writeInt(u64, image[offset..][0..8], value, .little);
}

test "exit registration is a pre-loader observation, never a callback receipt" {
    var c: [core_size]u8 = @splat(0);
    var g: [gpu_size]u8 = @splat(0);
    put(&c, 0xb490, @intFromPtr(&c) + 0x4a80);
    put(&c, 0xb4c0, @intFromPtr(&c) + 0x49d1);
    put(&c, 0xb4a8, 1);
    put(&c, 0xb4d8, 2);
    put(&g, 0xd8f8, @intFromPtr(&g) + 0x1774);
    g[0xc300 + 0x19] = 1;
    const empty = try sample(&c, &g, 1, 2);
    try std.testing.expect(empty.report.event_set == 0 and empty.report.platform == 0);
    put(&g, 0xd928, 0x162b0002);
    try std.testing.expectError(error.UnknownProfile, sample(&c, &g, 1, 2));
    put(&g, 0xcbe8, 0x162b0002);
    g[0xcbe0 + 0x19] = 1;
    g[0xcbe0 + 0x64] = 1;
    put(&g, 0xd980, 0x1234);
    const a = try sample(&c, &g, 1, 2);
    try std.testing.expect(a.report.aux_gate == 1 and a.report.event_set == 1 and a.report.suppressed == 0);
    put(&g, 0xd980, 0x5678);
    try std.testing.expectError(error.FirmwareDrift, agree(a, try sample(&c, &g, 1, 2)));
    g[0xd979] = 10;
    const blocked = try sample(&c, &g, 1, 2);
    try std.testing.expect((try agree(blocked, blocked)).suppressed == 1);
    g[0xd979] = 3;
    try std.testing.expectError(error.UnexpectedFlag, sample(&c, &g, 1, 2));
    try std.testing.expectError(error.StopBinding, sample(&c, &g, 2, 1));
    try std.testing.expectError(error.TextMismatch, checkText(&g, gpu_hash));
}
test "reject uncovered, conflicting and non firmware memory" {
    var rows = std.mem.zeroes([2]Descriptor);
    rows[0].type = .boot_services_code;
    rows[0].physical_start = 0x100000;
    rows[0].number_of_pages = 1;
    rows[1] = rows[0];
    rows[1].physical_start += 4096;
    const map = Map{ .ptr = @ptrCast(&rows), .info = .{ .key = @enumFromInt(1), .len = 2, .descriptor_version = 1, .descriptor_size = @sizeOf(Descriptor) } };
    try covered(map, 0x100000, 8192);
    try std.testing.expectError(error.MissingImagePage, covered(map, 0x100000, 8193));
    rows[1].type = .conventional_memory;
    try std.testing.expectError(error.UnsafeImagePage, covered(map, 0x100000, 8192));
    rows[1] = rows[0];
    try std.testing.expectError(error.UnsafeImagePage, covered(map, 0x100000, 4096));
}

// BIOS 186 platform driver. Never use the cached BAR or event as an address.
// A zero report means no qualified FV image was identified.
pub const Platform = extern struct {
    matched: u32 = 0,
    marker: u32 = 0,
    guarded: u32 = 0,
    gate: u32 = 0,
    bar: u32 = 0,
    slot: u32 = 0,
    passes: u32 = 0,
};
const PlatformSample = struct { report: Platform, base: u64, event: u64 };

pub fn platformSize(size: u64) bool {
    return size == 0x11ec0 or size == 0x12000;
}

fn platformSample(bytes: []const u8) !PlatformSample {
    const base = word(u64, bytes, 0x11e08);
    const event = word(u64, bytes, 0x11d58);
    const marker = word(u8, bytes, 0x11d52);
    const guarded = word(u8, bytes, 0xd751);
    const gate = word(u8, bytes, 0x11df0);
    if ((marker != 0 and marker != 10) or guarded > 1 or gate > 1) return error.PlatformFlags;
    return .{ .report = .{
        .matched = 1,
        .marker = @intFromBool(marker == 10),
        .guarded = guarded,
        .gate = gate,
        .bar = if (base == 0) 0 else if (base == 0xc0000000) 1 else 2,
        .slot = @intFromBool(event != 0),
    }, .base = base, .event = event };
}

pub fn platformCapture(bs: *efi.tables.BootServices, base: usize, size: u64) !Platform {
    if (!platformSize(size)) return error.WrongImageSize;
    var samples: [2]PlatformSample = undefined;
    for (&samples) |*s| {
        try covered(try bs.getMemoryMap(&buffer), base, 0x11ec0);
        const bytes = @as([*]const u8, @ptrFromInt(base))[0..0x11ec0];
        try checkText(bytes[0x240..0xcb20], "d2f55df78780dff11405febabd71b6cf997c228d0b475104a0c14f717d8aa64b");
        s.* = try platformSample(bytes);
    }
    if (!std.meta.eql(samples[0], samples[1])) return error.PlatformDrift;
    var result = samples[0].report;
    result.passes = 2;
    return result;
}

test "platform flags, opaque event and base classification" {
    var bytes: [0x12000]u8 = @splat(0);
    try std.testing.expect(!platformSize(0x11ebf) and !platformSize(0x12001));
    try std.testing.expectEqual(0, (try platformSample(&bytes)).report.bar);
    put(&bytes, 0x11e08, 0xc0000000);
    put(&bytes, 0x11d58, 0x123);
    bytes[0x11d52] = 10;
    bytes[0xd751] = 1;
    const r = (try platformSample(&bytes)).report;
    try std.testing.expect(r.bar == 1 and r.slot == 1 and r.guarded == 1 and r.marker == 1 and r.gate == 0);
    put(&bytes, 0x11e08, 0x1c0000000);
    try std.testing.expectEqual(2, (try platformSample(&bytes)).report.bar);
    for ([_]usize{ 0xd751, 0x11df0, 0x11d52 }) |i| {
        bytes[i] = 2;
        try std.testing.expectError(error.PlatformFlags, platformSample(&bytes));
        bytes[i] = 0;
    }
}
