// Protocol discovery only. Never model, dereference or call either interface.
// Keep protocol identities and pointers inside the observer, even on drift.
const std = @import("std");
const efi = std.os.uefi;
const Services = efi.tables.BootServices;

// Intel Framework CpuIo.h and PI CpuIo2.h respectively.
const legacy: efi.Guid align(8) = .{
    .time_low = 0xb0732526,
    .time_mid = 0x38c8,
    .time_high_and_version = 0x4b40,
    .clock_seq_high_and_reserved = 0x88,
    .clock_seq_low = 0x77,
    .node = .{ 0x61, 0xc7, 0xb0, 0x6a, 0xac, 0x45 },
};
const pi: efi.Guid align(8) = .{
    .time_low = 0xad61f191,
    .time_mid = 0xae5f,
    .time_high_and_version = 0x4c0e,
    .clock_seq_high_and_reserved = 0xb9,
    .clock_seq_low = 0xfa,
    .node = .{ 0xe8, 0x69, 0xd2, 0x88, 0xc6, 0x4f },
};

const Result = enum { ok, none, denied, unsup, empty, failed, skip, many, one, other };
const Sample = struct {
    locate: Result,
    handles: Result,
    get: Result = .skip,
    direct: ?*const anyopaque = null,
    handle: ?efi.Handle = null,
    opened: ?*anyopaque = null,
};

fn outcome(status: efi.Status, valid: bool) Result {
    return switch (status) {
        .success => if (valid) .ok else .empty,
        .not_found => .none,
        .access_denied => .denied,
        .unsupported => .unsup,
        else => .failed,
    };
}

fn sample(bs: *Services, guid: *const efi.Guid) !Sample {
    var row = Sample{ .locate = .failed, .handles = .failed };
    const direct = bs._locateProtocol(guid, null, &row.direct);
    row.locate = outcome(direct, row.direct != null);
    if (direct != .success) row.direct = null;

    // Repeat the exact handle lookup and passive GET of the previous trial.
    // No agent or controller association, exclusive open or driver binding.
    const list = bs.locateHandleBuffer(.{ .by_protocol = guid }) catch return row;
    const handles = list orelse {
        row.handles = .none;
        return row;
    };
    if (handles.len == 1) {
        row.handles = .one;
        row.handle = handles[0];
        const status = bs._openProtocol(handles[0], guid, &row.opened, null, null, .get_protocol);
        row.get = outcome(status, row.opened != null);
        if (status != .success) row.opened = null;
        if (row.get == .ok and row.locate == .ok and row.direct != row.opened) row.get = .other;
    } else {
        row.handles = if (handles.len == 0) .empty else .many;
    }
    bs.freePool(@ptrCast(handles.ptr)) catch return error.CleanupFailed;
    return row;
}

const State = enum { present, absent, unclear, changed };
fn state(a: Sample, b: Sample) State {
    if (!std.meta.eql(a, b)) return .changed;
    if (a.locate == .none and a.handles == .none and a.get == .skip) return .absent;
    if (a.locate == .ok and a.handles == .one and a.get == .ok and a.direct != null and a.direct == a.opened and a.handle != null) return .present;
    return .unclear;
}

// The host/OVMF simulation supplies its own BootServices and known
// provider. Do not return an interface or inspect a method table here.
pub fn verifyLegacyIdentity(bs: *Services, handle: efi.Handle, interface: *const anyopaque) !void {
    const a = try sample(bs, &legacy);
    const b = try sample(bs, &legacy);
    if (state(a, b) != .present or a.handle != handle or a.direct != interface)
        return error.LegacyIdentity;
}

// Only provider inspection may use this opaque identity. Require the
// two-pass pairing observed on the Pro (reversed in the OVMF control).
pub const Binding = struct { handle: efi.Handle, address: usize };
// Single-provider identity only. Do not call through the interface.
pub fn unique(bs: *Services, guid: *const efi.Guid) !Binding {
    const a = try sample(bs, guid);
    const b = try sample(bs, guid);
    if (state(a, b) != .present) return error.ProviderIdentity;
    return .{ .handle = a.handle.?, .address = @intFromPtr(a.direct.?) };
}

pub fn binding(bs: *Services, comptime fixture: bool) !Binding {
    const selected = if (fixture) &pi else &legacy;
    const other = if (fixture) &legacy else &pi;
    const a = try sample(bs, selected);
    const b = try sample(bs, other);
    const c = try sample(bs, selected);
    const d = try sample(bs, other);
    if (state(a, c) != .present or state(b, d) != .absent) return error.ProviderIdentity;
    return .{ .handle = a.handle.?, .address = @intFromPtr(a.direct.?) };
}

const Pair = struct {
    first: Sample,
    second: Sample,
    fn line(self: Pair, buf: []u8, label: []const u8) ![]const u8 {
        const a = self.first;
        const b = self.second;
        return std.fmt.bufPrint(buf, "{s} {s}/{s}/{s} -> {s}/{s}/{s} {s}", .{
            label,              @tagName(a.locate),  @tagName(a.handles), @tagName(a.get),
            @tagName(b.locate), @tagName(b.handles), @tagName(b.get),     @tagName(state(a, b)),
        });
    }
};

pub fn report(bs: *Services, release: u64, buf: *[220]u8) ![]const u8 {
    const old = try sample(bs, &legacy);
    const new = try sample(bs, &pi);
    const a = Pair{ .first = old, .second = try sample(bs, &legacy) };
    const b = Pair{ .first = new, .second = try sample(bs, &pi) };
    var left: [72]u8 = undefined;
    var right: [72]u8 = undefined;
    const alias: []const u8 = if (state(a.first, a.second) != .present or state(b.first, b.second) != .present) "n/a" else if (old.direct == new.direct) "yes" else "no";
    return std.fmt.bufPrint(buf, "PRO STOP CPU IO {x:0>16} locate/handles/get\r\n{s}\r\n{s}\r\nSame interface={s}. Loader stopped.", .{
        release, try a.line(&left, "Legacy"), try b.line(&right, "PI2"), alias,
    });
}

// Synthetic boot services return deliberately inaccessible tokens. Any
// attempt to read a method table through those pointers would fault.
const Fake = struct {
    const Mode = enum { absent, ok, deny, multiple, wrong, lost, moved, empty, bad_list, bad_free };
    var modes: [4]Mode = undefined;
    var rows: [2]efi.Handle = .{ @ptrFromInt(8), @ptrFromInt(16) };
    var calls: usize = 0;
    var opens: usize = 0;
    var frees: usize = 0;

    fn lookup(guid: *const efi.Guid, reg: ?efi.EventRegistration, iface: *?*const anyopaque) callconv(efi.cc) efi.Status {
        std.debug.assert(reg == null and calls < 4 and guid.eql(if (calls % 2 == 0) legacy else pi));
        const mode = modes[calls];
        calls += 1;
        if (mode == .absent) return .not_found;
        iface.* = @ptrFromInt(if (mode == .moved) @as(usize, 32) else 24);
        return .success;
    }
    fn handles(kind: efi.tables.LocateSearchType, guid: ?*const efi.Guid, key: ?*const anyopaque, n: *usize, out: *[*]efi.Handle) callconv(efi.cc) efi.Status {
        std.debug.assert(kind == .by_protocol and key == null and guid.?.eql(if (calls % 2 == 1) legacy else pi));
        const mode = modes[calls - 1];
        if (mode == .absent) return .not_found;
        if (mode == .bad_list) return .out_of_resources;
        n.* = if (mode == .multiple) 2 else 1;
        out.* = &rows;
        return .success;
    }
    fn get(handle: efi.Handle, guid: *const efi.Guid, iface: ?*?*anyopaque, agent: ?efi.Handle, controller: ?efi.Handle, attrs: efi.tables.OpenProtocolAttributes) callconv(efi.cc) efi.Status {
        std.debug.assert(handle == rows[0] and guid.eql(if (calls % 2 == 1) legacy else pi));
        std.debug.assert(agent == null and controller == null and attrs == .get_protocol);
        opens += 1;
        switch (modes[calls - 1]) {
            .deny => return .access_denied,
            .lost => return .unsupported,
            .empty => iface.?.* = null,
            .wrong => iface.?.* = @ptrFromInt(40),
            .moved => iface.?.* = @ptrFromInt(32),
            else => iface.?.* = @ptrFromInt(24),
        }
        return .success;
    }
    fn free(p: [*]align(8) u8) callconv(efi.cc) efi.Status {
        std.debug.assert(@intFromPtr(p) == @intFromPtr(&rows));
        frees += 1;
        return if (modes[calls - 1] == .bad_free) .invalid_parameter else .success;
    }
    fn services(input: [4]Mode) Services {
        modes = input;
        calls = 0;
        opens = 0;
        frees = 0;
        var bs: Services = undefined;
        bs._locateProtocol = lookup;
        bs._locateHandleBuffer = handles;
        bs._openProtocol = get;
        bs._freePool = free;
        return bs;
    }
    fn run(buf: *[220]u8, input: [4]Mode) ![]const u8 {
        var bs = services(input);
        return report(&bs, 0x1234, buf);
    }
};

test "stable legacy and PI discovery independently, both, or neither" {
    var buf: [220]u8 = undefined;
    for ([_]Fake.Mode{ .ok, .absent }) |a| {
        for ([_]Fake.Mode{ .ok, .absent }) |b| {
            const msg = try Fake.run(&buf, .{ a, b, a, b });
            const count: usize = @as(usize, @intFromBool(a == .ok)) + @as(usize, @intFromBool(b == .ok));
            try std.testing.expect(Fake.calls == 4 and Fake.opens == 2 * count and Fake.frees == Fake.opens);
            try std.testing.expectEqual(count, std.mem.count(u8, msg, "ok/one/ok -> ok/one/ok present"));
            try std.testing.expectEqual(2 - count, std.mem.count(u8, msg, "none/none/skip -> none/none/skip absent"));
            try std.testing.expect((std.mem.indexOf(u8, msg, "interface=yes") != null) == (count == 2));
        }
    }
}
test "ambiguity, nulls, open refusal and mismatched pointers are never availability" {
    var buf: [220]u8 = undefined;
    for ([_]Fake.Mode{ .multiple, .deny, .empty, .wrong, .lost, .bad_list }) |mode| {
        const msg = try Fake.run(&buf, @splat(mode));
        try std.testing.expectEqual(2, std.mem.count(u8, msg, "unclear"));
        try std.testing.expectEqual(@as(usize, if (mode == .multiple or mode == .bad_list) 0 else 4), Fake.opens);
        try std.testing.expectEqual(@as(usize, if (mode == .bad_list) 0 else 4), Fake.frees);
    }
}
test "interface change, disappearance, handle change and cleanup failure" {
    var buf: [220]u8 = undefined;
    const msg = try Fake.run(&buf, .{ .ok, .ok, .moved, .absent });
    try std.testing.expectEqual(2, std.mem.count(u8, msg, "changed"));
    const one = Sample{ .locate = .ok, .handles = .one, .get = .ok, .direct = @ptrFromInt(8), .opened = @ptrFromInt(8), .handle = @ptrFromInt(16) };
    var two = one;
    two.handle = @ptrFromInt(24);
    try std.testing.expect(state(one, two) == .changed);
    try std.testing.expectError(error.CleanupFailed, Fake.run(&buf, @splat(.bad_free)));
    try std.testing.expect(Fake.calls == 1 and Fake.frees == 1);
}

test "legacy inspection requires exactly the stable Pro pairing" {
    var bs = Fake.services(.{ .ok, .absent, .ok, .absent });
    const result = try binding(&bs, false);
    try std.testing.expect(result.handle == Fake.rows[0] and result.address == 24);
    try std.testing.expect(Fake.calls == 4 and Fake.opens == 2 and Fake.frees == 2);
    for ([_][4]Fake.Mode{
        .{ .ok, .ok, .ok, .ok },
        .{ .absent, .ok, .absent, .ok },
        .{ .ok, .absent, .moved, .absent },
        .{ .ok, .absent, .ok, .bad_list },
        .{ .ok, .absent, .wrong, .absent },
    }) |modes| {
        bs = Fake.services(modes);
        try std.testing.expectError(error.ProviderIdentity, binding(&bs, false));
    }
}
