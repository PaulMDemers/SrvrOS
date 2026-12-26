// Pro12,1 terminal observation. Only the existing fixed sampler supplies
// offsets. The pinned method never receives a value read from a register.
const std = @import("std");
const efi = std.os.uefi;
const Bs = efi.tables.BootServices;
const sampler = @import("prelimine.zig");
const provider = @import("cpu_provider.zig");
const ram = @import("cpu_ram.zig");
const Bridge = sampler.Bridge;
const Descriptor = efi.tables.MemoryDescriptor;
const Identity = provider.RamIdentity;

const Platform = struct {
    handle: efi.Handle,
    bridge: *Bridge,
    pci: usize,
    // Zero denotes the exact recorded hole accepted by checkMap.
    start: u64 = 0,
    pages: u64 = 0,
    kind: u32 = 0,
    attributes: u64 = 0,
};

fn select(bs: *Bs, handles: []const efi.Handle) !Platform {
    if (handles.len == 0 or handles.len > 32) return error.BridgeCount;
    var found: ?Platform = null;
    for (handles) |h| {
        const b = (try bs.openProtocol(Bridge, h, .{ .get_protocol = .{} })) orelse return error.NoBridge;
        if (b.segment != 0) continue;
        if (found != null) return error.AmbiguousBridge;
        found = .{ .handle = h, .bridge = b, .pci = @intFromPtr(b.pci_read orelse return error.MissingRead) };
    }
    return found orelse error.NoBridge;
}

fn admit(bs: *Bs, comptime Source: type, step: *[]const u8, maps: anytype) !Platform {
    step.* = "host and panel";
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &Bridge.guid })) orelse return error.NoBridge;
    const selected = select(bs, handles);
    bs.freePool(@ptrCast(handles.ptr)) catch return error.CleanupFailed;
    var p = try selected;
    try p.bridge.identity(false);
    step.* = "DMAR topology";
    try Source.verifyTopology(bs);
    step.* = "remapper map";
    if (@TypeOf(maps) != void) {
        // The terminal profile retains the two maps bracketing repeat().
        // Its fixed storage avoids changing the map for a pool request.
        try inspect(try maps.fetch(bs), &p);
        return p;
    }
    const info = try bs.getMemoryMapInfo();
    if (info.len == 0 or info.len > 4088 or info.descriptor_version != 1 or info.descriptor_size < @sizeOf(Descriptor) or
        info.descriptor_size > 256 or info.descriptor_size % @alignOf(Descriptor) != 0) return error.BadMap;
    const scratch = try bs.allocatePool(.loader_data, (info.len + 8) * info.descriptor_size);
    const checked = describeMap(bs, scratch, info.descriptor_size, &p);
    bs.freePool(scratch.ptr) catch return error.CleanupFailed;
    try checked;
    return p;
}

fn describeMap(bs: *Bs, scratch: []align(8) u8, size: usize, p: *Platform) !void {
    const map = try bs.getMemoryMap(scratch);
    if (map.info.descriptor_size != size or map.info.len > scratch.len / size) return error.BadMap;
    try inspect(map, p);
}

fn inspect(map: efi.tables.MemoryMapSlice, p: *Platform) !void {
    try sampler.checkMap(map);
    var it = map.iterator();
    while (it.next()) |d| {
        if (sampler.unit < d.physical_start or (sampler.unit - d.physical_start) / 4096 >= d.number_of_pages) continue;
        p.start = d.physical_start;
        p.pages = d.number_of_pages;
        p.kind = @intFromEnum(d.type);
        p.attributes = @bitCast(d.attribute);
    }
}

const Native = struct {
    pub fn verifyTopology(bs: *Bs) !void {
        try @import("peer_root").verifyTopology(bs);
    }
    pub fn identify(bs: *Bs, step: *[]const u8, base: usize) !Identity {
        return provider.ramIdentity(bs, false, step, base);
    }
};

fn Reader(comptime Source: type) type {
    return struct {
        bs: *Bs,
        step: *[]const u8,
        pages: *align(4096) ram.Pages,
        id: Identity,
        reads: usize = 0,

        pub fn verify(self: *@This()) !Identity {
            try ram.same(self.id, try Source.identify(self.bs, self.step, @intFromPtr(self.pages)));
            return self.id;
        }

        pub fn word(self: *@This(), comptime offset: u32) !u32 {
            switch (offset) {
                0, 8, 12, 16, 20, 28, 32, 36, 0xb8, 0xbc => {},
                else => @compileError("Outside shared VT-d observation"),
            }
            if (self.reads >= 30) return error.ExtraRead;
            _ = try self.verify();
            const label = if (self.reads < 15) "legacy sample 1" else "legacy sample 2";
            self.step.* = label;
            const p: *volatile ram.Pages = self.pages;
            p[1][ram.out] = 0xffffffff;
            try ram.check(p, 0xffffffff);
            try ram.slot(self.id);
            const read: ram.Read = @ptrFromInt(self.id.read);
            const status = read(@ptrFromInt(self.id.observed.binding.address), 2, sampler.unit + offset, 1, &self.pages[1][ram.out]);
            self.reads += 1;
            try ram.slot(self.id);
            const value = p[1][ram.out];
            try ram.check(p, value);
            if (status != .success) return error.LegacyStatus;
            if (value == 0xffffffff) return error.NoData;
            _ = try self.verify();
            self.step.* = label;
            try ram.check(p, value);
            return value;
        }
    };
}

fn measure(bs: *Bs, comptime Source: type, pages: *align(4096) ram.Pages, step: *[]const u8, maps: anytype) !sampler.Sample {
    const platform = try admit(bs, Source, step, maps);
    const id = try Source.identify(bs, step, @intFromPtr(pages));
    var reader = Reader(Source){ .bs = bs, .step = step, .pages = pages, .id = id };
    // The same binding and allocation must survive the RAM test and both
    // samples. Recheck platform after the control, before the first word.
    try ram.exercise(&reader, pages, step);
    if (!std.meta.eql(platform, try admit(bs, Source, step, maps))) return error.PlatformChanged;
    const snapshot = try sampler.repeat(&reader, false);
    if (reader.reads != 30) return error.ShortSample;
    if (!std.meta.eql(platform, try admit(bs, Source, step, maps))) return error.PlatformChanged;
    _ = try reader.verify();
    try ram.check(pages, snapshot.gsts);
    return snapshot;
}

pub fn run(bs: *Bs, comptime Source: type, step: *[]const u8) !sampler.Result {
    return sampler.Result.redact(try capture(bs, Source, step));
}

pub fn nativeMapped(bs: *Bs, step: *[]const u8, maps: anytype) !sampler.Sample {
    return captureWithMaps(bs, Native, step, maps);
}

pub fn nativeSample(bs: *Bs, step: *[]const u8) !sampler.Sample {
    return capture(bs, Native, step);
}

pub fn capture(bs: *Bs, comptime Source: type, step: *[]const u8) !sampler.Sample {
    return captureWithMaps(bs, Source, step, {});
}

pub fn captureWithMaps(bs: *Bs, comptime Source: type, step: *[]const u8, maps: anytype) !sampler.Sample {
    step.* = "legacy RAM allocation";
    const pages = try bs.allocatePages(.{ .max_address = @ptrFromInt(0x7ffff000) }, .loader_data, 2);
    const result = measure(bs, Source, @ptrCast(pages.ptr), step, maps);
    bs.freePages(pages) catch {
        step.* = "legacy RAM release";
        return error.ReleaseFailed;
    };
    return result;
}

pub fn describe(r: sampler.Result, release: u64, buffer: *[220]u8) ![]const u8 {
    return std.fmt.bufPrint(buffer, "PRO STOP LEGACY {x:0>16} RAM=4/4 freed\r\nVT-d x2 GSTS={x:0>8} TE={d} QIE={d} IRE={d}\r\nroot={d} IRTA-base={d} prior GSTS/root {s}\r\nTable identity unknown. Loader stopped.", .{
        release,                      r.gsts,                       r.gsts >> 31,                                         (r.gsts >> 26) & 1, (r.gsts >> 25) & 1,
        @intFromBool(r.root_present), @intFromBool(r.irta_present), if (r.historicalFieldsMatch()) "match" else "differ",
    });
}

pub fn report(bs: *Bs, release: u64, step: *[]const u8, buffer: *[220]u8) ![]const u8 {
    return describe(try run(bs, Native, step), release, buffer);
}
