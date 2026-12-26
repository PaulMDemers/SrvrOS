// Disposable host/OVMF fixture. Never obtain real EFI services or dereference
// a device address. The only data sources are the array below and constants.
const std = @import("std");
const efi = std.os.uefi;
const Bs = efi.tables.BootServices;
const D = efi.tables.MemoryDescriptor;
const probe = @import("legacy_prelimine.zig");
const sampler = @import("prelimine.zig");
const discovery = @import("cpu_io_discovery.zig");
const provider = @import("cpu_provider.zig");
const ram = @import("cpu_ram.zig");

const Fault = enum {
    none,
    gap,
    absent_root,
    allocation,
    release,
    bridge,
    host,
    panel,
    topology,
    ram_overlap,
    missing_map,
    bad_page,
    alias,
    replaced,
    retyped,
    cleanup,
    absent,
    pi2,
    wrong_binding,
    image,
    control,
    status,
    warning,
    empty,
    ones,
    before,
    after,
    source,
    method,
    late_provider,
    late_output,
    mutate,
    map_gap,
    map_mixed,
    map_change,
    map_resize,
    map_overlap,
    map_stride,
    map_length,
    map_error,
    map_reorder,
    map_early,
    map_last,
    map_unit,
    map_register,
};
var mapped = false;
var map_calls: usize = 0;
var mode: Fault = .none;
var at: usize = 0;
var gsts: u32 = 0;
var topologies: usize = 0;
var identities: usize = 0;
var controls: usize = 0;
var samples: usize = 0;
var freed: usize = 0;
var live = false;
var invalid = false;
var pending: usize = 0;
var pages: ram.Pages align(4096) = undefined;
var table: [4]usize = undefined;
var bridge: sampler.Bridge = undefined;
var handles: [2]efi.Handle = undefined;
var scratch: [1024]u8 align(8) = undefined;
var token: [4]u8 = undefined;

fn require(ok: bool) !void {
    if (!ok) return error.UnexpectedResult;
}
fn bad() efi.Status {
    invalid = true;
    return .access_denied;
}
fn alloc(kind: efi.tables.AllocateType, ty: efi.tables.MemoryType, count: usize, ptr: *[*]align(4096) efi.Page) callconv(efi.cc) efi.Status {
    if (live or kind != .max_address or ty != .loader_data or count != 2 or @intFromPtr(ptr.*) != 0x7ffff000) return bad();
    if (mode == .allocation) return .out_of_resources;
    ptr.* = @ptrCast(&pages);
    live = true;
    return .success;
}
fn release(ptr: [*]align(4096) efi.Page, count: usize) callconv(efi.cc) efi.Status {
    if (!live or count != 2 or @intFromPtr(ptr) != @intFromPtr(&pages)) return bad();
    freed += 1;
    live = false;
    return if (mode == .release) .not_found else .success;
}
fn pool(ty: efi.tables.MemoryType, size: usize, ptr: *[*]align(8) u8) callconv(efi.cc) efi.Status {
    if (!live or pending != 0 or ty != .loader_data or size > scratch.len) return bad();
    ptr.* = &scratch;
    pending = @intFromPtr(&scratch);
    return .success;
}
fn free(ptr: [*]align(8) u8) callconv(efi.cc) efi.Status {
    if (@intFromPtr(ptr) != pending) return bad();
    pending = 0;
    return if (mode == .cleanup and @intFromPtr(ptr) == @intFromPtr(&scratch) and topologies == at) .invalid_parameter else .success;
}
fn region(start: u64, n: u64) D {
    var d = std.mem.zeroes(D);
    d.type = .memory_mapped_io;
    d.physical_start = start;
    d.number_of_pages = n;
    d.attribute.uc = true;
    return d;
}
fn memory(size: *usize, buf: ?[*]align(8) u8, key: *efi.tables.MemoryMapKey, stride: *usize, version: *u32) callconv(efi.cc) efi.Status {
    if (mapped) {
        // Noncontiguous high synthetic addresses. This source accepts only
        // the three existing admission calls, with no outstanding pool.
        if (pending != 0 or buf == null or !live or map_calls >= 3 or
            topologies != map_calls + 1 or samples != (if (map_calls == 2) @as(usize, 30) else 0) or
            controls != (if (map_calls == 0) @as(usize, 0) else 4)) return bad();
        map_calls += 1;
        const root = 0x100123000;
        const ir = 0x200456000;
        var regions = [_]D{ region(sampler.unit, 1), region(root, 1), region(ir, 128), region(ir + 128 * 4096, 128) };
        for (regions[1..]) |*d| {
            d.type = .acpi_memory_nvs;
            d.attribute = @bitCast(@as(u64, 8));
        }
        if (mode == .map_early and map_calls == 1) regions[1].type = .loader_data;
        if (mode == .map_gap) regions[2].number_of_pages -= 1;
        if (mode == .map_mixed) {
            regions[3].type = .conventional_memory;
            regions[3].attribute.memory_runtime = true;
        }
        if (mode == .map_overlap) regions[2].number_of_pages += 1;
        if (map_calls == 3) switch (mode) {
            .map_change => regions[3].attribute.rp = true,
            .map_resize => regions[1].number_of_pages += 1,
            .map_reorder => std.mem.reverse(D, &regions),
            .map_last => regions[3].number_of_pages -= 1,
            .map_unit => regions[0].type = .reserved_memory_type,
            else => {},
        };
        if (mode == .map_error and at == map_calls) return .buffer_too_small;
        stride.* = if (mode == .map_stride and at == map_calls) 0 else 48;
        version.* = 1;
        key.* = @enumFromInt(map_calls);
        if (size.* < 48 * regions.len) return bad();
        size.* = 48 * regions.len - @as(usize, @intFromBool(mode == .map_length and at == map_calls));
        for (&regions, 0..) |*d, i| @memcpy(buf.?[i * 48 ..][0..@sizeOf(D)], std.mem.asBytes(d));
        return .success;
    }
    var rows = [_]D{ region(0xfed91000, 1), region(0x100000, 1) };
    if (mode == .gap) rows = .{ region(0xfed1c000, 4), region(0xffd70000, 48) };
    if (mode == .retyped and topologies == at) rows[0].type = .reserved_memory_type;
    if (mode == .ram_overlap) rows[0].type = .loader_data;
    if (mode == .bad_page) rows[0].attribute.rp = true;
    if (mode == .alias) rows[1] = rows[0];
    if (mode == .missing_map) rows[0].physical_start += 4096;
    key.* = @enumFromInt(1);
    stride.* = @sizeOf(D);
    version.* = 1;
    const capacity = size.*;
    size.* = @sizeOf(@TypeOf(rows));
    if (buf == null or capacity < size.*) return .buffer_too_small;
    if (@intFromPtr(buf.?) != pending or pending != @intFromPtr(&scratch)) return bad();
    @memcpy(buf.?[0..size.*], std.mem.asBytes(&rows));
    return .success;
}
fn pci(self: *sampler.Bridge, width: u32, address: u64, n: usize, out: *u32) callconv(efi.cc) efi.Status {
    if (self != &bridge or width != 2 or n != 1) return bad();
    out.* = switch (address) {
        0 => if (mode == .host) 0 else 0x16048086,
        0x20000 => 0x162b8086,
        0x2002c => if (mode == .panel) 0 else 0x013f106b,
        else => return bad(),
    };
    return .success;
}
const protocol = [_]u8{ 0x26, 0x25, 0x73, 0xb0, 0xc8, 0x38, 0x40, 0x4b, 0x88, 0x77, 0x61, 0xc7, 0xb0, 0x6a, 0xac, 0x45 };
fn legacy(g: *const efi.Guid) bool {
    return std.mem.eql(u8, std.mem.asBytes(g), &protocol);
}
fn present(g: *const efi.Guid) bool {
    if (legacy(g)) return mode != .absent;
    return mode == .pi2;
}
fn lookup(g: *const efi.Guid, reg: ?efi.EventRegistration, out: *?*const anyopaque) callconv(efi.cc) efi.Status {
    if (reg != null or pending != 0) return bad();
    if (!present(g)) return .not_found;
    out.* = &table;
    return .success;
}
fn list(kind: efi.tables.LocateSearchType, g: ?*const efi.Guid, key: ?*const anyopaque, n: *usize, out: *[*]efi.Handle) callconv(efi.cc) efi.Status {
    if (!live or pending != 0 or kind != .by_protocol or g == null or key != null) return bad();
    const root = g.?.eql(sampler.Bridge.guid);
    if (!root and !present(g.?)) return .not_found;
    handles[0] = if (!root) @ptrCast(&token[0]) else if (mode == .replaced and topologies + 1 == at) @ptrCast(&token[3]) else @ptrCast(&token[1]);
    handles[1] = @ptrCast(&token[2]);
    n.* = if (root and mode == .bridge) 2 else 1;
    out.* = &handles;
    pending = @intFromPtr(&handles);
    return .success;
}
fn get(h: efi.Handle, g: *const efi.Guid, out: ?*?*anyopaque, agent: ?efi.Handle, ctrl: ?efi.Handle, attr: efi.tables.OpenProtocolAttributes) callconv(efi.cc) efi.Status {
    if (pending != @intFromPtr(&handles) or (h != handles[0] and h != handles[1]) or agent != null or ctrl != null or attr != .get_protocol) return bad();
    if (g.eql(sampler.Bridge.guid)) out.?.* = &bridge else if (mode == .wrong_binding) out.?.* = &token else out.?.* = &table;
    return .success;
}

// Discovery, segment-zero PCI checks and map admission use the real code.
// The platform DMAR check and Apple image census have synthetic outcomes.
const Source = struct {
    pub fn verifyTopology(_: *Bs) !void {
        topologies += 1;
        if (mode == .topology and topologies == at) return error.ForeignDmar;
    }
    pub fn identify(bs: *Bs, _: *[]const u8, base: usize) !provider.RamIdentity {
        try require(live and base == @intFromPtr(&pages));
        identities += 1;
        const binding = try discovery.binding(bs, false);
        try require(binding.address == @intFromPtr(&table));
        if (mode == .late_output and samples == at and identities == 11 + at * 2) pages[1][513] ^= 1;
        return .{ .observed = .{ .binding = binding, .image = .{ .base = if (mode == .image and identities == at) 0x400000 else 0x300000, .size = 4096, .handle = @ptrCast(&token[2]) }, .count = if (mode == .late_provider and samples == at) 2 else 1 }, .read = @intFromPtr(&read) };
    }
};

fn read(self: *anyopaque, width: u32, address: u64, count: usize, dst: *anyopaque) callconv(efi.cc) efi.Status {
    if (!live or pending != 0 or @intFromPtr(self) != @intFromPtr(&table) or width != 2 or count != 1 or @intFromPtr(dst) != @intFromPtr(&pages[1][513])) return bad();
    const output: *u32 = @ptrCast(@alignCast(dst));
    const indices = [_]usize{ 16, 257, 512, 1007 };
    if (controls < 4) {
        if (topologies != 1 or address != @intFromPtr(&pages[0][indices[controls]])) return bad();
        output.* = pages[0][indices[controls]];
        controls += 1;
        if (mode == .control and controls == at) output.* ^= 1;
        return .success;
    }
    const order = [_]u32{ 28, 0, 12, 8, 12, 20, 16, 20, 36, 32, 36, 188, 184, 188, 28 };
    const off = order[samples % order.len];
    if (topologies != 2 or samples >= 30 or address != 0xfed91000 + off or output.* != 0xffffffff) return bad();
    samples += 1;
    if (mode == .empty and samples == at) return .success;
    output.* = switch (off) {
        28 => gsts,
        0 => 0x10,
        12 => 0xd2008c,
        8 => 0x20660462,
        16 => 0xf010da,
        20 => 0,
        36 => if (mode == .absent_root) 0 else 1,
        32 => if (mode == .absent_root) 0 else 0x123000,
        188 => 2,
        184 => if (mapped) (if (mode == .map_register and samples > 15) @as(u32, 0x45600e) else 0x45600f) else 0x456007,
        else => return bad(),
    };
    if (samples == at) switch (mode) {
        .status => return .device_error,
        .warning => return .warn_stale_data,
        .ones => output.* = 0xffffffff,
        .before => pages[1][512] ^= 1,
        .after => pages[1][514] ^= 1,
        .source => pages[0][0] ^= 1,
        .method => table[0] = 0,
        .mutate => output.* ^= 0x1000,
        else => {},
    };
    return .success;
}

fn trial(f: Fault, index: usize, status: u32) !sampler.Result {
    return sampler.Result.redact(try simulated(f, index, status));
}

pub fn pairedSample() !sampler.Sample {
    const result = try simulated(.none, 0, 0xc3000000);
    try require(controls == 4 and samples == 30 and identities == 72 and topologies == 3);
    return result;
}

fn simulated(f: Fault, index: usize, status: u32) !sampler.Sample {
    var step: []const u8 = "";
    return execute(f, index, status, &step, {});
}

pub fn mappedSample(comptime scenario: []const u8, step: *[]const u8, maps: anytype) !sampler.Sample {
    const fault = comptime std.meta.stringToEnum(Fault, scenario) orelse @compileError("bad scenario");
    return execute(fault, 0, 0xc3000000, step, maps);
}

fn execute(f: Fault, index: usize, status: u32, step: *[]const u8, maps: anytype) !sampler.Sample {
    mapped = @TypeOf(maps) != void;
    map_calls = 0;
    mode = f;
    at = index;
    gsts = status;
    controls = 0;
    samples = 0;
    topologies = 0;
    identities = 0;
    freed = 0;
    invalid = false;
    live = false;
    pending = 0;
    table = .{ @intFromPtr(&read), 0, 0, 0 };
    bridge = std.mem.zeroes(sampler.Bridge);
    bridge.pci_read = pci;
    var bs: Bs = undefined;
    bs._allocatePages = alloc;
    bs._freePages = release;
    bs._allocatePool = pool;
    bs._freePool = free;
    bs._getMemoryMap = memory;
    bs._openProtocol = get;
    bs._locateHandleBuffer = list;
    bs._locateProtocol = lookup;
    const result = probe.captureWithMaps(&bs, Source, step, maps);
    if (result) |_| {
        if (mapped) try require(controls == 4 and samples == 30 and identities == 72 and topologies == 3 and map_calls == 3);
    } else |_| {}
    if (invalid or pending != 0 or live or freed != @as(usize, @intFromBool(f != .allocation))) return error.BadFixture;
    return result;
}

fn refuse(f: Fault, index: usize, expected: anyerror, n: usize) !void {
    if (trial(f, index, 0x41000000)) |_| return error.MissedFault else |err| {
        if (err != expected) return err;
        try require(samples == n);
    }
}

fn exercise() !void {
    for ([_]u32{ 0x41000000, 0xc1000000, 0xc3000000, 0x45000000 }) |status| {
        const r = try trial(.none, 0, status);
        try require(r.gsts == status and r.root_present and r.irta_present and r.historicalFieldsMatch() == (status == 0x41000000));
        try require(identities == 72 and controls == 4 and samples == 30 and topologies == 3);
        var buf: [220]u8 = undefined;
        const line = try probe.describe(r, 1, &buf);
        try require(std.mem.indexOf(u8, line, "123000") == null and std.mem.indexOf(u8, line, "456007") == null);
        if (status == 0x41000000) try require(std.mem.eql(u8, line, "PRO STOP LEGACY 0000000000000001 RAM=4/4 freed\r\nVT-d x2 GSTS=41000000 TE=0 QIE=0 IRE=0\r\nroot=1 IRTA-base=1 prior GSTS/root match\r\nTable identity unknown. Loader stopped."));
    }
    try require((try trial(.gap, 0, 0x41000000)).historicalFieldsMatch());
    try require(!(try trial(.absent_root, 0, 0x41000000)).historicalFieldsMatch());
    const early = [_]Fault{ .allocation, .bridge, .host, .panel, .ram_overlap, .missing_map, .bad_page, .alias, .absent, .pi2, .wrong_binding };
    const why = [_]anyerror{ error.OutOfResources, error.AmbiguousBridge, error.WrongHost, error.WrongPanelHost, error.UnitOverlap, error.NoUnit, error.UnitOverlap, error.UnitOverlap, error.ProviderIdentity, error.ProviderIdentity, error.ProviderIdentity };
    for (early, why) |f, err| {
        try refuse(f, 0, err, 0);
        try require(controls == 0);
    }
    for (1..4) |i| {
        const n: usize = if (i == 3) 30 else 0;
        try refuse(.topology, i, error.ForeignDmar, n);
        try refuse(.cleanup, i, error.CleanupFailed, n);
        if (i > 1) {
            try refuse(.replaced, i, error.PlatformChanged, n);
            try refuse(.retyped, i, error.PlatformChanged, n);
        }
    }
    try refuse(.release, 0, error.ReleaseFailed, 30);
    for (1..5) |i| {
        try refuse(.control, i, error.WrongValue, 0);
        try require(controls == i);
    }
    for (2..73) |i| try refuse(.image, i, error.ProviderDrift, if (i <= 11) 0 else @min(30, (i - 11) / 2));
    const faults = [_]Fault{ .status, .warning, .empty, .ones, .before, .after, .source, .method, .late_output, .late_provider };
    const errs = [_]anyerror{ error.LegacyStatus, error.LegacyStatus, error.NoData, error.NoData, error.OutputGuard, error.OutputGuard, error.SourceChanged, error.MethodChanged, error.WrongValue, error.ProviderDrift };
    for (1..31) |i| {
        for (faults, errs) |f, err| try refuse(f, i, err, i);
        if (trial(.mutate, i, 0x41000000)) |_| return error.MutationAccepted else |err| switch (err) {
            error.TornPair, error.ForeignUnit, error.UnitChanged, error.StatusChanged => {},
            else => return err,
        }
    }
}

test "legacy RAM and remapper transaction with simulated platform and firmware" {
    try exercise();
}
fn trace(msg: []const u8) void {
    for (msg) |byte| asm volatile ("outb %[b], %[port]"
        :
        : [b] "{al}" (byte),
          [port] "{dx}" (@as(u16, 0xe9)),
    );
}
pub fn main() efi.Status {
    // Only emit debug port markers in the disposable QEMU guest.
    var features: u32 = undefined;
    var signature: u32 = undefined;
    asm volatile ("cpuid"
        : [_] "={ecx}" (features),
          [_] "={eax}" (signature),
        : [_] "{eax}" (@as(u32, 1)),
        : .{ .ebx = true, .edx = true });
    if (features >> 31 == 0) return .unsupported;
    exercise() catch |err| {
        trace("FAIL ");
        trace(@errorName(err));
        trace("\n");
        return .aborted;
    };
    trace("PASS legacy integration good=6 word_faults=330 identity_faults=71 platform_and_cleanup=22 controls=4\n");
    asm volatile ("outl %[v], %[port]"
        :
        : [v] "{eax}" (@as(u32, 0x10)),
          [port] "{dx}" (@as(u16, 0xf4)),
    );
    return .success;
}

// The descriptor profile is a separate module dependency. Keep ordinary
// legacy simulations and the same-boot vector independent of it.
pub fn exerciseMaps() !void {
    const terminal = @import("legacy_descriptors.zig");
    const Static = struct {
        var storage: terminal.Bracket = .{};
    };
    const maps = &Static.storage;
    var step: []const u8 = "";
    var line: [220]u8 = undefined;
    defer maps.clear();
    for ([_]Fault{ .none, .map_early, .map_reorder, .map_gap, .map_mixed }) |f| {
        maps.count = 0;
        const sample = try execute(f, 0, 0xc3000000, &step, maps);
        const r = try maps.classify(sample);
        try require(r.root.complete() and r.root.kind == .acpi_memory_nvs and r.interrupt.pages == 256);
        try require(r.interrupt.covered == (if (f == .map_gap) @as(u16, 255) else 256));
        try require(r.interrupt.types == (if (f == .map_mixed) @as(u16, 0x480) else 0x400));
        const text = try terminal.describe(r, 1, &line);
        try require(std.mem.indexOf(u8, text, "123000") == null and std.mem.indexOf(u8, text, "45600") == null);
        try require(std.mem.endsWith(u8, text, "No grant. Loader stopped."));
        if (f == .map_mixed) try require(std.mem.indexOf(u8, text, "D=8000000000000000") != null);
        if (f == .map_gap) try require(std.mem.indexOf(u8, text, "I 255/256") != null);
    }
    for ([_]Fault{ .map_change, .map_resize, .map_last, .map_overlap, .absent_root, .none }, [_]anyerror{ error.DescriptorDrift, error.DescriptorDrift, error.DescriptorDrift, error.AmbiguousMap, error.InvalidAddress, error.UnexpectedProfile }) |f, expected| {
        maps.count = 0;
        const sample = try execute(f, 0, if (f == .none) 0x41000000 else 0xc3000000, &step, maps);
        if (maps.classify(sample)) |_| return error.MissedFault else |err| if (err != expected) return err;
    }
    for (1..4) |i| {
        for ([_]Fault{ .map_error, .map_stride, .map_length }) |f| {
            maps.count = 0;
            const expected: anyerror = if (f == .map_error) error.MapUnavailable else error.BadMap;
            if (execute(f, i, 0xc3000000, &step, maps)) |_| return error.MissedFault else |err| if (err != expected) return err;
            try require(map_calls == i and samples == (if (i == 3) @as(usize, 30) else 0));
        }
    }
    for ([_]Fault{ .map_unit, .map_register, .release, .image, .control, .allocation }, [_]anyerror{ error.PlatformChanged, error.UnitChanged, error.ReleaseFailed, error.ProviderDrift, error.WrongValue, error.OutOfResources }, [_]usize{ 0, 0, 0, 72, 1, 0 }) |f, expected, index| {
        maps.count = 0;
        if (execute(f, index, 0xc3000000, &step, maps)) |_| return error.MissedFault else |err| if (err != expected) return err;
    }
}
