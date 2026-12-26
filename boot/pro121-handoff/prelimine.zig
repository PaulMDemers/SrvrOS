// Read-only shared remapper observation. No DMA mapping, register write,
// command, table walk or raw CPU MMIO fallback. Never authorize a handoff.
const std = @import("std");
const efi = std.os.uefi;
const Bs = efi.tables.BootServices;
const Descriptor = efi.tables.MemoryDescriptor;
pub const unit = 0xfed91000;
const Read = *const fn (*Bridge, u32, u64, usize, *u32) callconv(efi.cc) efi.Status;
pub const Bridge = extern struct {
    unused0: [7]usize,
    pci_read: ?Read,
    unused2: [10]usize,
    segment: u32,

    pub const guid: efi.Guid align(8) = .{
        .time_low = 0x2f707ebb,
        .time_mid = 0x4a1a,
        .time_high_and_version = 0x11d4,
        .clock_seq_high_and_reserved = 0x9a,
        .clock_seq_low = 0x38,
        .node = .{ 0, 0x90, 0x27, 0x3f, 0xc1, 0x4d },
    };

    fn read(self: *Bridge, op: ?Read, address: u64) !u32 {
        const invoke = op orelse return error.MissingRead;
        var value: u32 = 0xffffffff;
        if (invoke(self, 2, address, 1, &value) != .success or value == 0xffffffff)
            return error.BridgeRead;
        return value;
    }

    pub fn identity(self: *Bridge, comptime emulated: bool) !void {
        if (self.segment != 0 or try self.read(self.pci_read, 0) !=
            (if (emulated) @as(u32, 0x29c08086) else 0x16048086)) return error.WrongHost;
        if (!emulated and (try self.read(self.pci_read, 0x20000) != 0x162b8086 or
            try self.read(self.pci_read, 0x2002c) != 0x013f106b)) return error.WrongPanelHost;
    }
};

comptime {
    if (@offsetOf(Bridge, "pci_read") != 0x38 or
        @offsetOf(Bridge, "segment") != 0x90) @compileError("Wrong x64 root bridge layout");
}

fn locate(bs: *Bs) !*Bridge {
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &Bridge.guid })) orelse return error.NoBridge;
    defer bs.freePool(@ptrCast(handles.ptr)) catch {};
    if (handles.len == 0 or handles.len > 32) return error.BridgeCount;
    var result: ?*Bridge = null;
    for (handles) |h| {
        // No agent handle. Never close somebody else's GET record.
        const b = (try bs.openProtocol(Bridge, h, .{ .get_protocol = .{} })) orelse return error.NoBridge;
        if (b.segment != 0) continue;
        if (result != null) return error.AmbiguousBridge;
        result = b;
    }
    return result orelse error.NoBridge;
}

// Require unambiguous non-RAM coverage or the specific bounded gap from
// the Pro kernel receipt. A hole in an arbitrary map is insufficient.
pub fn checkMap(map: efi.tables.MemoryMapSlice) !void {
    if (map.info.descriptor_version != 1 or map.info.len == 0 or map.info.len > 4096 or
        map.info.descriptor_size < @sizeOf(Descriptor) or map.info.descriptor_size > 256 or
        map.info.descriptor_size % @alignOf(Descriptor) != 0) return error.BadMap;
    var regions = map.iterator();
    var covered = false;
    var gap_clear = true;
    var lower = false;
    var upper = false;
    while (regions.next()) |d| {
        const start = d.physical_start;
        if (start % 4096 != 0 or d.number_of_pages == 0 or
            d.number_of_pages > (std.math.maxInt(u64) - start) / 4096) return error.BadMap;
        const end = start + d.number_of_pages * 4096;
        const reserved = d.type == .reserved_memory_type or d.type == .memory_mapped_io;
        if (end > unit and start < unit + 4096) {
            if (covered or !reserved or !d.attribute.uc or d.attribute.rp or d.attribute.memory_runtime)
                return error.UnitOverlap;
            covered = true;
        }
        if (end <= 0xfed1c000 or start >= 0xffda0000) continue;
        if (reserved and start == 0xfed1c000 and end == 0xfed20000 and !lower) {
            lower = true;
        } else if (reserved and start == 0xffd70000 and end == 0xffda0000 and !upper) {
            upper = true;
        } else gap_clear = false;
    }
    if (!covered and !(gap_clear and lower and upper)) return error.NoUnit;
}

fn qualify(bs: *Bs, bridge: *Bridge) !void {
    try bridge.identity(false);
    try @import("peer_root").verifyTopology(bs);
    const info = try bs.getMemoryMapInfo();
    if (info.len > 4088 or info.descriptor_size < @sizeOf(Descriptor) or
        info.descriptor_size > 256 or info.descriptor_size % @alignOf(Descriptor) != 0) return error.BadMap;
    const scratch = try bs.allocatePool(.loader_data, (info.len + 8) * info.descriptor_size);
    defer bs.freePool(scratch.ptr) catch {};
    const map = try bs.getMemoryMap(scratch);
    if (map.info.descriptor_size != info.descriptor_size or map.info.len > info.len + 8) return error.BadMap;
    try checkMap(map);
}

// EFI_CPU_IO2_PROTOCOL.Mem.Read uses CPU physical addresses. The
// remapper need not lie within any PCI root bridge memory window.
const CpuIo = extern struct {
    mem_read: ?*const fn (*CpuIo, u32, u64, usize, *u32) callconv(efi.cc) efi.Status,
    unused: [3]usize,
    pub const guid: efi.Guid align(8) = .{
        .time_low = 0xad61f191,
        .time_mid = 0xae5f,
        .time_high_and_version = 0x4c0e,
        .clock_seq_high_and_reserved = 0xb9,
        .clock_seq_low = 0xfa,
        .node = .{ 0xe8, 0x69, 0xd2, 0x88, 0xc6, 0x4f },
    };
    fn get(bs: *Bs) !*CpuIo {
        const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &guid })) orelse return error.NoCpuIo;
        defer bs.freePool(@ptrCast(handles.ptr)) catch {};
        if (handles.len != 1) return error.AmbiguousCpuIo;
        return (try bs.openProtocol(CpuIo, handles[0], .{ .get_protocol = .{} })) orelse error.NoCpuIo;
    }
    fn read(self: *CpuIo, addr: u64) !u32 {
        const invoke = self.mem_read orelse return error.MissingRead;
        var v: u32 = 0xffffffff;
        if (invoke(self, 2, addr, 1, &v) != .success or v == 0xffffffff) return error.CpuIoRead;
        return v;
    }
};

fn Reader(comptime emulated: bool) type {
    return struct {
        cpu: *CpuIo,
        fn word(self: @This(), comptime off: u32) !u32 {
            const base = if (emulated) 0xfed90000 else unit;
            switch (off) {
                0, 8, 12, 16, 20, 28, 32, 36, 0xb8, 0xbc => return self.cpu.read(base + off),
                else => @compileError("Outside VT-d observation set"),
            }
        }
    };
}

fn pair(io: anytype, comptime offset: u32) !u64 {
    const high = try io.word(offset + 4);
    const low = try io.word(offset);
    if (high != try io.word(offset + 4)) return error.TornPair;
    return (@as(u64, high) << 32) | low;
}

pub const Sample = struct { gsts: u32, version: u32, cap: u64, ecap: u64, root: u64, irta: u64 };
fn sample(io: anytype, comptime emulated: bool) !Sample {
    const status = try io.word(28);
    const version = try io.word(0);
    const cap = try pair(io, 8);
    const ecap = try pair(io, 16);
    if (ecap & 8 == 0 or (!emulated and (version != 0x10 or cap != 0x00d2008c20660462 or
        ecap != 0x00f010da))) return error.ForeignUnit;
    const root = try pair(io, 32);
    const irta = try pair(io, 0xb8);
    if (status != try io.word(28)) return error.StatusChanged;
    return .{ .gsts = status, .version = version, .cap = cap, .ecap = ecap, .root = root, .irta = irta };
}

pub fn repeat(io: anytype, comptime emulated: bool) !Sample {
    const first = try sample(io, emulated);
    if (!std.meta.eql(first, try sample(io, emulated))) return error.UnitChanged;
    return first;
}

// Deliberately omit both addresses. The archived kernel reported only
// root presence. Neither table identity nor continuity can be inferred.
pub const Result = struct {
    gsts: u32,
    root_present: bool,
    irta_present: bool,
    pub fn redact(s: Sample) Result {
        return .{ .gsts = s.gsts, .root_present = s.root != 0, .irta_present = s.irta & ~@as(u64, 4095) != 0 };
    }
    pub fn historicalFieldsMatch(self: Result) bool {
        return self.gsts == 0x41000000 and self.root_present;
    }
};

pub fn observe(bs: *Bs) !Result {
    const b = try locate(bs);
    const cpu = try CpuIo.get(bs);
    try qualify(bs, b);
    const snapshot = try repeat(Reader(false){ .cpu = cpu }, false);
    if (try locate(bs) != b or try CpuIo.get(bs) != cpu) return error.BridgeChanged;
    try qualify(bs, b);
    return Result.redact(snapshot);
}

// Only referenced by the disposable Q35 preloader. Check the exact
// pointers internally against the emulated prepared arenas.
pub fn fixtureSnapshot(bs: *Bs, root: u64) !Sample {
    const b = try locate(bs);
    try b.identity(true);
    const s = try repeat(Reader(true){ .cpu = try CpuIo.get(bs) }, true);
    try b.identity(true);
    if (s.root != root or s.irta != 0x8afa7007) return error.UnexpectedTables;
    return s;
}

pub fn fixture(bs: *Bs, root: u64) !u32 {
    return (try fixtureSnapshot(bs, root)).gsts;
}

const Fake = struct {
    var step: usize = 0;
    var fail: usize = 99;
    var flip: usize = 99;
    var gsts: u32 = 0x41000000;
    var count: usize = 0;
    const order = [_]u32{ 28, 0, 12, 8, 12, 20, 16, 20, 36, 32, 36, 0xbc, 0xb8, 0xbc, 28 };
    fn mem(_: *CpuIo, width: u32, addr: u64, n: usize, p: *u32) callconv(efi.cc) efi.Status {
        const i = step;
        step += 1;
        const offset = order[i % order.len];
        if (addr != unit + offset or width != 2 or n != 1 or i == fail) return .device_error;
        p.* = switch (offset) {
            28 => gsts,
            0 => 0x10,
            12 => 0x00d2008c,
            8 => 0x20660462,
            16 => 0xf010da,
            32 => 0x100000,
            0xb8 => 0x201007,
            else => 0,
        };
        if (i == flip) p.* ^= 4096;
        if (i == count) p.* = 0xffffffff;
        return .success;
    }
    fn run(f: usize, mutate: usize, sentinel: usize, state: u32) !Result {
        var b = std.mem.zeroes(CpuIo);
        b.mem_read = mem;
        step = 0;
        fail = f;
        flip = mutate;
        count = sentinel;
        gsts = state;
        return Result.redact(try repeat(Reader(false){ .cpu = &b }, false));
    }
};

test "two fixed read sequences, no table access, exact historical comparison" {
    const t = std.testing;
    const good = try Fake.run(99, 99, 99, 0x41000000);
    try t.expect(good.historicalFieldsMatch() and good.irta_present and Fake.step == 30);
    for ([_]u32{ 0xc1000000, 0xc3000000, 0x45000000, 0x43000000, 0x40000000, 0 }) |gsts| {
        const changed = try Fake.run(99, 99, 99, gsts);
        try t.expect(!changed.historicalFieldsMatch() and changed.gsts == gsts);
    }
    var missing = good;
    missing.root_present = false;
    try t.expect(!missing.historicalFieldsMatch());
}

test "every transport failure, all-ones read and single-register change refuses" {
    const t = std.testing;
    for (0..30) |i| {
        try t.expectError(error.CpuIoRead, Fake.run(i, 99, 99, 0x41000000));
        try t.expectEqual(i + 1, Fake.step);
        try t.expectError(error.CpuIoRead, Fake.run(99, 99, i, 0x41000000));
        try t.expectEqual(i + 1, Fake.step);
        if (Fake.run(99, i, 99, 0x41000000)) |_| return error.MutationAccepted else |err| switch (err) {
            error.TornPair, error.StatusChanged, error.ForeignUnit, error.UnitChanged => {},
            else => return err,
        }
    }
}

fn region(base: u64, pages: u64) Descriptor {
    var d = std.mem.zeroes(Descriptor);
    d.physical_start = base;
    d.number_of_pages = pages;
    d.attribute.uc = true;
    return d;
}
fn memory(rows: []Descriptor) efi.tables.MemoryMapSlice {
    return .{ .info = .{ .descriptor_size = @sizeOf(Descriptor), .descriptor_version = 1, .key = @enumFromInt(0), .len = rows.len }, .ptr = @ptrCast(rows.ptr) };
}
test "only a bounded exact Pro gap or unambiguous non-RAM page" {
    const t = std.testing;
    var rows = [_]Descriptor{ region(0xffd70000, 48), region(0xfed1c000, 4), region(unit, 1) };
    try checkMap(memory(rows[0..2]));
    try t.expectError(error.NoUnit, checkMap(memory(rows[0..1])));
    rows[2] = rows[1];
    try t.expectError(error.NoUnit, checkMap(memory(&rows)));
    rows[2] = region(unit + 4096, 1);
    try t.expectError(error.NoUnit, checkMap(memory(&rows)));
    rows[2] = region(unit, 1);
    try checkMap(memory(&rows));
    rows[2].type = .memory_mapped_io;
    try checkMap(memory(&rows));
    rows[2].attribute.rp = true;
    try t.expectError(error.UnitOverlap, checkMap(memory(&rows)));
    rows[2].attribute.rp = false;
    rows[2].type = .conventional_memory;
    try t.expectError(error.UnitOverlap, checkMap(memory(&rows)));
    rows[2] = region(unit, 1);
    rows[1] = rows[2];
    try t.expectError(error.UnitOverlap, checkMap(memory(&rows)));
    rows[1] = region(0xfffffffffffff000, 1);
    try t.expectError(error.BadMap, checkMap(memory(&rows)));
}
