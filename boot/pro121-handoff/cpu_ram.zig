// Terminal, count-one EFI Mem.Read check. No caller-supplied read address,
// user input, register offsets, write method, or continuation to Limine.
const std = @import("std");
const efi = std.os.uefi;
const provider = @import("cpu_provider.zig");
const Services = efi.tables.BootServices;
pub const Read = *const fn (*anyopaque, u32, u64, usize, *anyopaque) callconv(efi.cc) efi.Status;
const Page = [1024]u32;
pub const Pages = [2]Page;
const Case = struct { index: usize, value: u32, label: []const u8 };
const cases = [_]Case{
    .{ .index = 16, .value = 0x01234567, .label = "RAM read 1" },
    .{ .index = 257, .value = 0x89abcdef, .label = "RAM read 2" },
    .{ .index = 512, .value = 0xfedcba98, .label = "RAM read 3" },
    .{ .index = 1007, .value = 0x76543210, .label = "RAM read 4" },
};
pub const out = 513;
const guard: u32 = 0x3cb47a5e;
comptime {
    if (@sizeOf(Pages) != 2 * @sizeOf(efi.Page) or @sizeOf(Read) != 8) @compileError("EFI x64 required");
    for (cases) |c| if (c.index >= 1024 or c.value == guard) @compileError("invalid RAM control");
}

fn source(i: usize) u32 {
    for (cases) |c| if (i == c.index) return c.value;
    return 0xa5120000 | @as(u32, @intCast(i));
}

pub fn check(p: *const volatile Pages, expected: u32) !void {
    for (0..1024) |i| {
        if (p[0][i] != source(i)) return error.SourceChanged;
        if (i != out and p[1][i] != guard) return error.OutputGuard;
    }
    if (p[1][out] != expected) return error.WrongValue;
}

pub fn slot(id: provider.RamIdentity) !void {
    const actual: *const volatile usize = @ptrFromInt(id.observed.binding.address);
    if (actual.* != id.read) return error.MethodChanged;
}

pub fn same(id: provider.RamIdentity, other: provider.RamIdentity) !void {
    if (!std.meta.eql(id, other)) return error.ProviderDrift;
}

pub fn exercise(ctx: anytype, pages: *align(4096) Pages, step: *[]const u8) !void {
    const p: *volatile Pages = pages;
    const id = try ctx.verify();
    try same(id, try ctx.verify());
    step.* = "RAM patterns";
    for (0..1024) |i| {
        p[0][i] = source(i);
        p[1][i] = guard;
    }
    for (cases) |c| {
        try same(id, try ctx.verify());
        step.* = c.label;
        p[1][out] = guard;
        try check(p, guard);
        try slot(id);
        // Call only the pinned image-relative entry, never a new slot value.
        const read: Read = @ptrFromInt(id.read);
        const status = read(@ptrFromInt(id.observed.binding.address), 2, @intFromPtr(&pages[0][c.index]), 1, &pages[1][out]);
        try slot(id);
        switch (status) {
            .success => {},
            .invalid_parameter => return error.InvalidRead,
            .unsupported => return error.UnsupportedRead,
            else => return error.ReadStatus,
        }
        try check(p, c.value);
        try same(id, try ctx.verify());
        step.* = c.label;
        try check(p, c.value);
    }
}

fn Context(comptime fixture: bool) type {
    return struct {
        bs: *Services,
        step: *[]const u8,
        base: usize,
        fn verify(self: @This()) !provider.RamIdentity {
            return provider.ramIdentity(self.bs, fixture, self.step, self.base);
        }
    };
}

fn run(bs: *Services, comptime Inspector: type, step: *[]const u8) !void {
    step.* = "RAM allocation";
    const pages = try bs.allocatePages(.{ .max_address = @ptrFromInt(0x7ffff000) }, .loader_data, 2);
    const ctx = Inspector{ .bs = bs, .step = step, .base = @intFromPtr(pages.ptr) };
    const result = exercise(ctx, @ptrCast(pages.ptr), step);
    bs.freePages(pages) catch {
        step.* = "RAM release";
        return error.ReleaseFailed;
    };
    return result;
}

pub fn report(bs: *Services, comptime fixture: bool, release: u64, step: *[]const u8, buf: *[220]u8) ![]const u8 {
    try run(bs, Context(fixture), step);
    step.* = "RAM report";
    return std.fmt.bufPrint(buf, "PRO STOP CPU RAM {x:0>16} {s}\r\nMem.Read u32 count=1 matched=4/4\r\nProvider stable. Guards intact. Pages freed.\r\nNo VT-d reads. Loader stopped.", .{ release, if (fixture) "PI2 VM" else "Legacy" });
}

const Mock = struct {
    bs: *Services,
    step: *[]const u8,
    base: usize,
    const Fault = enum { ok, allocation, release, unsupported, invalid, failed, warning, stale, wrong, before, after, source, slot, drift, admission };
    var memory: Pages align(4096) = undefined;
    var method: usize = undefined;
    var fault: Fault = .ok;
    var at: usize = 0;
    var calls: usize = 0;
    var checks: usize = 0;
    var frees: usize = 0;

    fn alloc(kind: efi.tables.AllocateType, ty: efi.tables.MemoryType, count: usize, address: *[*]align(4096) efi.Page) callconv(efi.cc) efi.Status {
        std.debug.assert(kind == .max_address and ty == .loader_data and count == 2 and @intFromPtr(address.*) == 0x7ffff000);
        if (fault == .allocation) return .out_of_resources;
        address.* = @ptrCast(&memory);
        return .success;
    }
    fn free(address: [*]align(4096) efi.Page, count: usize) callconv(efi.cc) efi.Status {
        std.debug.assert(count == 2 and @intFromPtr(address) == @intFromPtr(&memory));
        frees += 1;
        return if (fault == .release) .not_found else .success;
    }
    fn verify(self: @This()) !provider.RamIdentity {
        std.debug.assert(self.base == @intFromPtr(&memory));
        checks += 1;
        if (fault == .admission) return error.UnsafeRam;
        return .{ .observed = .{ .binding = .{ .address = @intFromPtr(&method), .handle = @ptrFromInt(16) }, .image = .{ .base = 0x200000, .size = 4096, .handle = @ptrFromInt(24) }, .count = if (fault == .drift and calls == at) 3 else 2 }, .read = @intFromPtr(&read) };
    }
    fn read(this: *anyopaque, width: u32, address: u64, count: usize, dst: *anyopaque) callconv(efi.cc) efi.Status {
        std.debug.assert(@intFromPtr(this) == @intFromPtr(&method) and width == 2 and count == 1);
        std.debug.assert(address == @intFromPtr(&memory[0][cases[calls].index]) and address & 3 == 0 and @intFromPtr(dst) == @intFromPtr(&memory[1][out]));
        const src: *const u32 = @ptrFromInt(address);
        const result: *u32 = @ptrCast(@alignCast(dst));
        calls += 1;
        if (calls != at or fault != .stale) result.* = src.*;
        if (calls == at) switch (fault) {
            .failed => return .device_error,
            .unsupported => return .unsupported,
            .invalid => return .invalid_parameter,
            .warning => return .warn_stale_data,
            .wrong => result.* ^= 1,
            .before => memory[1][out - 1] ^= 1,
            .after => memory[1][out + 1] ^= 1,
            .source => memory[0][0] ^= 1,
            .slot => method = 0,
            else => {},
        };
        return .success;
    }
    fn trial(mode: Fault, index: usize) !void {
        fault = mode;
        at = index;
        calls = 0;
        checks = 0;
        frees = 0;
        method = @intFromPtr(&read);
        var bs: Services = undefined;
        bs._allocatePages = alloc;
        bs._freePages = free;
        var step: []const u8 = "";
        return run(&bs, Mock, &step);
    }
};

test "four guarded reads and all identity checks finish before release" {
    try Mock.trial(.ok, 0);
    try std.testing.expect(Mock.calls == 4 and Mock.checks == 10 and Mock.frees == 1);
}

test "no reads on failed admission and no success on failed cleanup" {
    const t = std.testing;
    try t.expectError(error.OutOfResources, Mock.trial(.allocation, 0));
    try t.expect(Mock.calls == 0 and Mock.frees == 0);
    try t.expectError(error.UnsafeRam, Mock.trial(.admission, 0));
    try t.expect(Mock.calls == 0 and Mock.frees == 1);
    try t.expectError(error.ReleaseFailed, Mock.trial(.release, 0));
    try t.expect(Mock.calls == 4 and Mock.frees == 1);
}

test "every failed read stops immediately and releases exactly once" {
    const modes = [_]Mock.Fault{ .unsupported, .invalid, .failed, .warning, .stale, .wrong, .before, .after, .source, .slot, .drift };
    const errors = [_]anyerror{ error.UnsupportedRead, error.InvalidRead, error.ReadStatus, error.ReadStatus, error.WrongValue, error.WrongValue, error.OutputGuard, error.OutputGuard, error.SourceChanged, error.MethodChanged, error.ProviderDrift };
    for (modes, errors) |mode, expected| {
        for (1..5) |i| {
            try std.testing.expectError(expected, Mock.trial(mode, i));
            try std.testing.expect(Mock.calls == i and Mock.frees == 1);
        }
    }
}
