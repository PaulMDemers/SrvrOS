// Terminal inspection only. All protocol slots are integers. No method is
// invoked, no register is sampled and no pointer is printed or published.
const std = @import("std");
const efi = std.os.uefi;
const discovery = @import("cpu_io_discovery.zig");
const files = @import("file_paths.zig");
const Services = efi.tables.BootServices;
const Loaded = efi.protocol.LoadedImage;
const Map = efi.tables.MemoryMapSlice;
const Descriptor = efi.tables.MemoryDescriptor;
const Range = struct { handle: efi.Handle, base: usize, size: usize };
pub const Profile = struct {
    runtime: bool,
    file: [16]u8,
    size: usize,
    text: usize,
    end: usize,
    hash: [64]u8,
    table: usize,
    slots: [4]usize,
    revision: ?u64 = null,
    count: usize = 4,

    fn length(self: Profile) usize {
        return 8 * (self.count + @as(usize, @intFromBool(self.revision != null)));
    }
};

// Q35/OVMF only. CpuIo2Dxe in the separately identified fixture ROM.
const ovmf = Profile{
    .runtime = false,
    .file = .{ 0xe7, 0x1f, 0x9b, 0xa1, 0xbc, 0xc1, 0xf8, 0x49, 0x87, 0x5f, 0x54, 0xa5, 0xd5, 0x42, 0x44, 0x3f },
    .size = 0x11c0,
    .text = 0x240,
    .end = 0xf80,
    .table = 0xf80,
    .hash = "5e8e9b0538c6530fccac769fac95961b92c891a361b5330dc3d466ff85f1953b".*,
    .slots = .{ 0x933, 0xb1b, 0x586, 0x722 },
};

// MacBookPro12,1 186.0.0.0.0. InstallProtocolInterface at RVA b8c
// receives the Framework GUID at e80 and the relocated table at eb0.
// This is an EFI runtime driver, unlike the OVMF control.
const apple = Profile{
    .runtime = true,
    .file = .{ 0x9f, 0x59, 0xe7, 0xba, 0x6b, 0x3c, 0xb7, 0x43, 0xbd, 0xf0, 0x9c, 0xe0, 0x7a, 0xa9, 0x1a, 0xa6 },
    .size = 0xfc0,
    .text = 0x240,
    .end = 0xe80,
    .table = 0xeb0,
    .hash = "4d4f70aec2c2a76dc2bc50260c18f63f72bc748b259bf71f0bf1ce858acabc09".*,
    .slots = .{ 0x628, 0x6de, 0x798, 0x8bf },
};

var ranges: [512]Range = undefined;
var buffer: [131072]u8 align(8) = undefined;

fn owner(images: []const Range, address: usize, profile: Profile) !Range {
    if (profile.count == 0 or profile.count > 4) return error.Layout;
    if (address < 0x100000 or address & 7 != 0 or address > 0x00007fffffffffff - profile.length()) return error.BadTable;
    var found: ?Range = null;
    for (images, 0..) |r, i| {
        if (r.size > std.math.maxInt(usize) - r.base) return error.BadExtent;
        for (images[0..i]) |prev| if (prev.handle == r.handle) return error.DuplicateImage;
        if (r.size == 0 or address >= r.base + r.size or address + profile.length() <= r.base) continue;
        if (found != null or address < r.base or address + profile.length() > r.base + r.size) return error.TableOverlap;
        found = r;
    }
    const r = found orelse return error.TableOutsideImages;
    if (r.base < 0x100000 or r.base > 0x00007fffffffffff or r.base & 4095 != 0 or r.size > 0x00007fffffffffff - r.base or
        (r.size != profile.size and r.size != std.mem.alignForward(usize, profile.size, 4096))) return error.ProviderExtent;
    if (address - r.base != profile.table or profile.table + profile.length() > profile.size) return error.TableOffset;
    for (images) |other| if (other.handle != r.handle and other.size != 0 and other.base < r.base + r.size and r.base < other.base + other.size)
        return error.ImageOverlap;
    return r;
}

fn codeType(profile: Profile) efi.tables.MemoryType {
    return if (profile.runtime) .runtime_services_code else .boot_services_code;
}

fn coverage(map: Map, r: Range, profile: Profile) !void {
    if (map.info.descriptor_version != 1 or map.info.descriptor_size < @sizeOf(Descriptor) or
        map.info.descriptor_size % 8 != 0 or map.info.descriptor_size > 256 or
        map.info.len > buffer.len / map.info.descriptor_size) return error.BadMap;
    var offset: usize = 0;
    while (offset < r.size) : (offset += 4096) {
        const page = r.base + offset;
        var seen = false;
        var it = map.iterator();
        while (it.next()) |d| {
            if (d.physical_start & 4095 != 0 or d.number_of_pages == 0 or
                d.number_of_pages > (std.math.maxInt(u64) - d.physical_start) / 4096) return error.BadMap;
            if (page < d.physical_start or (page - d.physical_start) / 4096 >= d.number_of_pages) continue;
            if (seen or d.type != codeType(profile) or d.attribute.rp or d.attribute.memory_runtime != profile.runtime or d.attribute.xp)
                return error.UnsafePage;
            seen = true;
        }
        if (!seen) return error.MissingPage;
    }
}

pub fn inspect(image: []const u8, profile: Profile) !void {
    const base = @intFromPtr(image.ptr);
    if (profile.count == 0 or profile.count > 4) return error.Layout;
    if (image.len < profile.size or profile.text >= profile.end or profile.end > profile.table or
        profile.table + profile.length() > profile.size or (base + profile.table) & 7 != 0) return error.Layout;
    var hash: [32]u8 = undefined;
    std.crypto.hash.sha2.Sha256.hash(image[profile.text..profile.end], &hash, .{});
    if (!std.mem.eql(u8, &std.fmt.bytesToHex(hash, .lower), &profile.hash)) return error.ProviderText;
    const table: [*]const volatile u64 = @ptrCast(@alignCast(image[profile.table..].ptr));
    if (profile.revision) |rev| if (table[0] != rev) return error.Revision;
    const start = @intFromBool(profile.revision != null);
    for (profile.slots[0..profile.count], start..) |offset, i| {
        if (offset < profile.text or offset >= profile.end) return error.CodeExtent;
        if (table[i] != base + offset) return error.MethodOffset;
    }
}

fn census(bs: *Services) !usize {
    const list = (try bs.locateHandleBuffer(.{ .by_protocol = &Loaded.guid })) orelse return error.NoImages;
    const result = enumerate(bs, list);
    bs.freePool(@ptrCast(list.ptr)) catch return error.CleanupFailed;
    return result;
}

fn enumerate(bs: *Services, list: []const efi.Handle) !usize {
    if (list.len == 0 or list.len > ranges.len) return error.ImageLimit;
    for (list, 0..) |h, i| {
        const image = (try bs.openProtocol(Loaded, h, .{ .get_protocol = .{} })) orelse return error.NoImage;
        ranges[i] = .{ .handle = h, .base = @intFromPtr(image.image_base), .size = image.image_size };
    }
    return list.len;
}

pub const Observation = struct { binding: discovery.Binding, image: Range, count: usize };
fn observe(bs: *Services, comptime fixture: bool, comptime profile: Profile, step: *[]const u8) !Observation {
    step.* = "protocol identity";
    const binding = try discovery.binding(bs, fixture);
    const observation = try checked(bs, binding, profile, step);
    step.* = "provider recheck";
    if (!std.meta.eql(binding, try discovery.binding(bs, fixture))) return error.ProviderDrift;
    return observation;
}

pub fn checked(bs: *Services, binding: discovery.Binding, comptime profile: Profile, step: *[]const u8) !Observation {
    step.* = "provider census";
    const n = try census(bs);
    const r = try owner(ranges[0..n], binding.address, profile);
    step.* = "provider file";
    const loaded = (try bs.openProtocol(Loaded, r.handle, .{ .get_protocol = .{} })) orelse return error.NoImage;
    const path = files.relative(loaded);
    if (@intFromPtr(loaded.image_base) != r.base or loaded.image_size != r.size or
        path.status != .fv_file or
        !std.mem.eql(u8, std.mem.asBytes(&path.file), &profile.file)) return error.ProviderFile;
    step.* = "provider pages";
    if (loaded.image_code_type != codeType(profile)) return error.ProviderType;
    try coverage(try bs.getMemoryMap(&buffer), r, profile);
    step.* = "provider code and table";
    const bytes: [*]const u8 = @ptrFromInt(r.base);
    try inspect(bytes[0..r.size], profile);
    return .{ .binding = binding, .image = r, .count = n };
}

fn agree(a: Observation, b: Observation) !void {
    if (!std.meta.eql(a, b)) return error.ProviderDrift;
}

pub fn report(bs: *Services, comptime fixture: bool, release: u64, step: *[]const u8, buf: *[220]u8) ![]const u8 {
    const profile = if (fixture) ovmf else apple;
    const first = try observe(bs, fixture, profile, step);
    try agree(first, try observe(bs, fixture, profile, step));
    step.* = "provider report";
    return describe(profile, fixture, release, buf);
}

fn describe(comptime profile: Profile, comptime fixture: bool, release: u64, buf: *[220]u8) ![]const u8 {
    const g = comptime std.mem.bytesToValue(efi.Guid, &profile.file);
    const id = comptime std.fmt.comptimePrint("{x:0>8}-{x:0>4}-{x:0>4}-{x:0>2}{x:0>2}-{x}", .{ g.time_low, g.time_mid, g.time_high_and_version, g.clock_seq_high_and_reserved, g.clock_seq_low, &g.node });
    return std.fmt.bufPrint(buf, "PRO STOP CPU PROVIDER {x:0>16} x2 {s}\r\nFV={s}\r\nTable RVA={x} Mem.Read RVA={x} text=match slots=4\r\nNo method calls. Loader stopped.", .{
        release, if (fixture) "PI2 VM" else "Legacy", id, profile.table, profile.slots[0],
    });
}

test "terminal output has the FV file ID and relative addresses only" {
    var buf: [220]u8 = undefined;
    try std.testing.expectEqualStrings("PRO STOP CPU PROVIDER 0000000000000001 x2 PI2 VM\r\nFV=a19b1fe7-c1bc-49f8-875f-54a5d542443f\r\nTable RVA=f80 Mem.Read RVA=933 text=match slots=4\r\nNo method calls. Loader stopped.", try describe(ovmf, true, 1, &buf));
}

const candidate = Range{ .handle = @ptrFromInt(0x1000), .base = 0x200000, .size = ovmf.size };
test "the full table must belong to exactly one bounded image at its pinned offset" {
    const t = std.testing;
    const address = candidate.base + ovmf.table;
    const single = [_]Range{candidate};
    try t.expectEqual(candidate, try owner(&single, address, ovmf));
    try t.expectError(error.BadTable, owner(&single, address + 1, ovmf));
    try t.expectError(error.BadTable, owner(&single, std.math.maxInt(usize) - 7, ovmf));
    try t.expectError(error.TableOffset, owner(&single, address + 8, ovmf));
    try t.expectError(error.TableOutsideImages, owner(&single, address + 4096, ovmf));
    try t.expectError(error.TableOverlap, owner(&single, candidate.base + candidate.size - 8, ovmf));
    var pair = [_]Range{ candidate, candidate };
    try t.expectError(error.DuplicateImage, owner(&pair, address, ovmf));
    pair[1].handle = @ptrFromInt(0x2000);
    try t.expectError(error.TableOverlap, owner(&pair, address, ovmf));
    pair[1].base += 4096;
    try t.expectError(error.ImageOverlap, owner(&pair, address, ovmf));
    pair[1].base = std.math.maxInt(usize) - 1024;
    try t.expectError(error.BadExtent, owner(&pair, address, ovmf));
}

test "every page has one readable boot code descriptor" {
    const t = std.testing;
    var rows = [_]Descriptor{std.mem.zeroes(Descriptor)} ** 2;
    for (&rows, 0..) |*d, i| {
        d.type = .boot_services_code;
        d.physical_start = candidate.base + i * 4096;
        d.number_of_pages = 1;
    }
    var map = Map{ .info = .{ .descriptor_size = @sizeOf(Descriptor), .descriptor_version = 1, .key = @enumFromInt(0), .len = rows.len }, .ptr = @ptrCast(&rows) };
    try coverage(map, candidate, ovmf);
    inline for (.{ "xp", "rp", "memory_runtime" }) |attr| {
        @field(rows[1].attribute, attr) = true;
        try t.expectError(error.UnsafePage, coverage(map, candidate, ovmf));
        @field(rows[1].attribute, attr) = false;
    }
    rows[1].type = .memory_mapped_io;
    try t.expectError(error.UnsafePage, coverage(map, candidate, ovmf));
    rows[1] = rows[0];
    try t.expectError(error.UnsafePage, coverage(map, candidate, ovmf));
    map.info.len = 1;
    try t.expectError(error.MissingPage, coverage(map, candidate, ovmf));
    map.info.descriptor_size = 0;
    try t.expectError(error.BadMap, coverage(map, candidate, ovmf));
}

test "synthetic image rejects code changes, short extents and every altered method" {
    const t = std.testing;
    var bytes: [8192]u8 align(4096) = @splat(0);
    var profile = ovmf;
    var hash: [32]u8 = undefined;
    std.crypto.hash.sha2.Sha256.hash(bytes[profile.text..profile.end], &hash, .{});
    profile.hash = std.fmt.bytesToHex(hash, .lower);
    for (profile.slots, 0..) |offset, i| {
        std.mem.writeInt(u64, bytes[profile.table + i * 8 ..][0..8], @intFromPtr(&bytes) + offset, .little);
    }
    try inspect(&bytes, profile);
    try t.expectError(error.Layout, inspect(bytes[0 .. profile.size - 1], profile));
    for (0..4) |i| {
        bytes[profile.table + i * 8] ^= 1;
        try t.expectError(error.MethodOffset, inspect(&bytes, profile));
        bytes[profile.table + i * 8] ^= 1;
    }
    bytes[profile.end - 1] ^= 1;
    try t.expectError(error.ProviderText, inspect(&bytes, profile));
    bytes[profile.end - 1] ^= 1;
    profile.slots[0] = profile.end;
    try t.expectError(error.CodeExtent, inspect(&bytes, profile));
}

test "changing identity, image or census invalidates the observation" {
    const a = Observation{ .binding = .{ .handle = @ptrFromInt(0x3000), .address = candidate.base + ovmf.table }, .image = candidate, .count = 4 };
    try agree(a, a);
    var b = a;
    b.count += 1;
    try std.testing.expectError(error.ProviderDrift, agree(a, b));
    b = a;
    b.image.base += 4096;
    try std.testing.expectError(error.ProviderDrift, agree(a, b));
    b = a;
    b.binding.address += 8;
    try std.testing.expectError(error.ProviderDrift, agree(a, b));
}

test "Apple runtime page, offsets and file identifier are separate from OVMF" {
    const t = std.testing;
    const r = Range{ .handle = candidate.handle, .base = candidate.base, .size = apple.size };
    var row = std.mem.zeroes(Descriptor);
    row.physical_start = r.base;
    row.number_of_pages = 1;
    row.type = .runtime_services_code;
    const map = Map{ .info = .{ .descriptor_size = @sizeOf(Descriptor), .descriptor_version = 1, .key = @enumFromInt(0), .len = 1 }, .ptr = @ptrCast(&row) };
    try t.expectError(error.UnsafePage, coverage(map, r, apple));
    row.attribute.memory_runtime = true;
    try coverage(map, r, apple);
    try t.expectError(error.UnsafePage, coverage(map, r, ovmf));
    row.type = .boot_services_code;
    try t.expectError(error.UnsafePage, coverage(map, r, apple));
    try t.expectEqual(r, try owner(&.{r}, r.base + apple.table, apple));
    try t.expectError(error.ProviderExtent, owner(&.{r}, r.base + apple.table, ovmf));
    var buf: [220]u8 = undefined;
    try t.expectEqualStrings("PRO STOP CPU PROVIDER 0000000000000001 x2 Legacy\r\nFV=bae7599f-3c6b-43b7-bdf0-9ce07aa91aa6\r\nTable RVA=eb0 Mem.Read RVA=628 text=match slots=4\r\nNo method calls. Loader stopped.", try describe(apple, false, 1, &buf));
}

// The RAM trial keeps its allocations out of every loaded image. Only
// accept conventional loader data, below 2 GiB, with write-back support.
fn ramMap(map: Map, base: usize, images: []const Range) !void {
    if (base < 0x100000 or base > 0x80000000 - 8192 or base & 4095 != 0) return error.RamExtent;
    for (images) |r| {
        if (r.size > std.math.maxInt(usize) - r.base) return error.BadExtent;
        if (r.size != 0 and r.base < base + 8192 and r.base + r.size > base) return error.RamImage;
    }
    if (map.info.descriptor_version != 1 or map.info.descriptor_size < @sizeOf(Descriptor) or
        map.info.descriptor_size % 8 != 0 or map.info.descriptor_size > 256 or
        map.info.len > buffer.len / map.info.descriptor_size) return error.BadMap;
    for (0..2) |index| {
        const page = base + index * 4096;
        var seen = false;
        var it = map.iterator();
        while (it.next()) |d| {
            if (d.physical_start & 4095 != 0 or d.number_of_pages == 0 or
                d.number_of_pages > (std.math.maxInt(u64) - d.physical_start) / 4096) return error.BadMap;
            if (page < d.physical_start or (page - d.physical_start) / 4096 >= d.number_of_pages) continue;
            const a = d.attribute;
            if (seen or d.type != .loader_data or !a.wb or a.memory_runtime or a.wp or a.rp or a.ro or a.nv or a.sp)
                return error.UnsafeRam;
            seen = true;
        }
        if (!seen) return error.MissingRam;
    }
}

pub const RamIdentity = struct { observed: Observation, read: usize };
pub fn ramIdentity(bs: *Services, comptime fixture: bool, step: *[]const u8, base: usize) !RamIdentity {
    const profile = if (fixture) ovmf else apple;
    const observed = try observe(bs, fixture, profile, step);
    step.* = "RAM ownership";
    try ramMap(try bs.getMemoryMap(&buffer), base, ranges[0..observed.count]);
    return .{ .observed = observed, .read = observed.image.base + profile.slots[0] };
}

test "RAM pages must be distinct from loaded images and fully covered by ordinary loader data" {
    const t = std.testing;
    const base = 0x800000;
    var rows = [_]Descriptor{std.mem.zeroes(Descriptor)} ** 2;
    for (&rows, 0..) |*d, i| {
        d.physical_start = base + i * 4096;
        d.number_of_pages = 1;
        d.type = .loader_data;
        d.attribute.wb = true;
    }
    var map = Map{ .ptr = @ptrCast(&rows), .info = .{ .descriptor_size = @sizeOf(Descriptor), .descriptor_version = 1, .len = 2, .key = @enumFromInt(0) } };
    try ramMap(map, base, &.{candidate});
    for ([_]usize{ 0, base + 4, 0x7ffff000, 0x80000000, std.math.maxInt(usize) }) |bad|
        try t.expectError(error.RamExtent, ramMap(map, bad, &.{}));
    for ([_]usize{ base - 1, base, base + 8191 }) |addr| {
        var overlap = candidate;
        overlap.base = addr;
        try t.expectError(error.RamImage, ramMap(map, base, &.{overlap}));
    }
    for (&rows) |*row| {
        inline for (.{ "wp", "rp", "memory_runtime", "ro", "nv", "sp", "wb" }) |name| {
            @field(row.attribute, name) = !@field(row.attribute, name);
            try t.expectError(error.UnsafeRam, ramMap(map, base, &.{}));
            @field(row.attribute, name) = !@field(row.attribute, name);
        }
        row.type = .memory_mapped_io;
        try t.expectError(error.UnsafeRam, ramMap(map, base, &.{}));
        row.type = .loader_data;
    }
    map.info.len = 1;
    try t.expectError(error.MissingRam, ramMap(map, base, &.{}));
    map.info.len = 2;
    rows[0].number_of_pages = 2;
    try t.expectError(error.UnsafeRam, ramMap(map, base, &.{}));
    map.info.len = 1;
    try ramMap(map, base, &.{});
    rows[0].number_of_pages = 0;
    try t.expectError(error.BadMap, ramMap(map, base, &.{}));
}
