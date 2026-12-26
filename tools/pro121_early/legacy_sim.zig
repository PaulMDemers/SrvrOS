// No system table or native address source. All callbacks, handles and
// values belong to this fixture. Only the EFI x64 ABI is real.
const std = @import("std");
const efi = std.os.uefi;
const discovery = @import("discovery");
const sampler = @import("sampler");
const Services = efi.tables.BootServices;
const Protocol = extern struct {
    read: ?*const fn (*Protocol, u32, u64, usize, *anyopaque) callconv(efi.cc) efi.Status,
    unused: [3]usize,
};
extern var mock_provider: Protocol;
extern var mock_buffer: extern struct { before: u32, word: u32, after: u32 };
extern var mock_calls: u32;
extern var mock_unexpected: u32;
extern fn mock_read(*Protocol, u32, u64, usize, *anyopaque) callconv(efi.cc) efi.Status;
extern fn mock_reset(status: u32, failure: u32, index: u32) void;

comptime {
    if (@sizeOf(Protocol) != 32 or @offsetOf(Protocol, "read") != 0 or @sizeOf(efi.Status) != 8 or
        @sizeOf(@TypeOf(mock_buffer)) != 12) @compileError("Expected x64 Framework CPU I/O");
}

// Only this fixed provider and method are callable. Even a different
// non-null method in the same table must fail before the next read.
fn validateMethod() !void {
    const p: *const volatile Protocol = &mock_provider;
    if (p.read != &mock_read) return error.Method;
}

const Reader = struct {
    pub fn word(_: @This(), comptime offset: u32) !u32 {
        switch (offset) {
            0, 8, 12, 16, 20, 28, 32, 36, 0xb8, 0xbc => {},
            else => @compileError("Outside the Pro sampling sequence"),
        }
        const table: *const volatile Protocol = &mock_provider;
        const read = table.read orelse return error.Method;
        if (read != &mock_read) return error.Method;
        mock_buffer = .{ .before = 0x12efef12, .word = 0xffffffff, .after = 0xaabbccdd };
        const result = read(&mock_provider, 2, @as(u64, 0x100004000) + offset, 1, &mock_buffer.word);
        try validateMethod();
        if (mock_buffer.before != 0x12efef12 or mock_buffer.after != 0xaabbccdd) return error.Guard;
        switch (result) {
            .success => {},
            .unsupported => return error.Unsupported,
            .invalid_parameter => return error.Invalid,
            .device_error => return error.Device,
            else => return error.Status,
        }
        if (mock_buffer.word == 0xffffffff) return error.NoData;
        return mock_buffer.word;
    }
};

const Discovery = struct {
    const Failure = enum { normal, absent, duplicate, refused, wrong, replaced, moved };
    const guid = [_]u8{ 0x26, 0x25, 0x73, 0xb0, 0xc8, 0x38, 0x40, 0x4b, 0x88, 0x77, 0x61, 0xc7, 0xb0, 0x6a, 0xac, 0x45 };
    var tokens: [2]u8 = .{ 0, 0 };
    var list: [2]efi.Handle = undefined;
    var attempt: u32 = 0;
    var fail_at: u32 = 0;
    var failure: Failure = .normal;
    var pending = false;
    var invalid = false;

    fn check(ok: bool) void {
        if (!ok) invalid = true;
    }
    fn legacy(id: *const efi.Guid) bool {
        return std.mem.eql(u8, std.mem.asBytes(id), &guid);
    }
    fn fault() Failure {
        return if (fail_at == attempt) failure else .normal;
    }
    fn lookup(id: *const efi.Guid, registration: ?efi.EventRegistration, out: *?*const anyopaque) callconv(efi.cc) efi.Status {
        check(!pending and registration == null and legacy(id));
        attempt += 1;
        if (fault() == .absent) return .not_found;
        out.* = if (fault() == .replaced) &tokens[1] else @as(*const anyopaque, &mock_provider);
        return .success;
    }
    fn handles(kind: efi.tables.LocateSearchType, id: ?*const efi.Guid, key: ?*const anyopaque, n: *usize, out: *[*]efi.Handle) callconv(efi.cc) efi.Status {
        check(!pending and kind == .by_protocol and id != null and legacy(id.?) and key == null);
        if (fault() == .absent) return .not_found;
        list = .{ @ptrCast(&tokens[0]), @ptrCast(&tokens[1]) };
        if (fault() == .moved) list[0] = @ptrCast(&tokens[1]);
        n.* = if (fault() == .duplicate) 2 else 1;
        out.* = &list;
        pending = true;
        return .success;
    }
    fn get(h: efi.Handle, id: *const efi.Guid, out: ?*?*anyopaque, agent: ?efi.Handle, controller: ?efi.Handle, attr: efi.tables.OpenProtocolAttributes) callconv(efi.cc) efi.Status {
        check(pending and h == list[0] and legacy(id) and agent == null and controller == null and attr == .get_protocol);
        if (fault() == .refused) return .access_denied;
        out.?.* = if (fault() == .wrong or fault() == .replaced) &tokens[1] else @as(*anyopaque, &mock_provider);
        return .success;
    }
    fn free(p: [*]align(8) u8) callconv(efi.cc) efi.Status {
        check(pending and @intFromPtr(p) == @intFromPtr(&list));
        pending = false;
        return .success;
    }
    fn verify() !void {
        var bs: Services = undefined;
        bs._locateProtocol = lookup;
        bs._locateHandleBuffer = handles;
        bs._openProtocol = get;
        bs._freePool = free;
        try discovery.verifyLegacyIdentity(&bs, @ptrCast(&tokens[0]), &mock_provider);
        try validateMethod();
    }
};

fn run(status: u32, failure: u32, index: u32, lookup: Discovery.Failure, at: u32) !void {
    mock_reset(status, failure, index);
    Discovery.attempt = 0;
    Discovery.fail_at = at;
    Discovery.failure = lookup;
    Discovery.invalid = false;
    Discovery.pending = false;
    if (failure == 12) mock_provider.read = null;
    try Discovery.verify();
    const s = try sampler.repeat(Reader{}, false);
    try Discovery.verify();
    if (s.gsts != status or s.root != 0x100123000 or s.irta != 0x200456007) return error.BadSample;
}

fn require(ok: bool) !void {
    if (!ok) return error.Fixture;
}
fn clean() !void {
    try require(!Discovery.pending and !Discovery.invalid and mock_unexpected == 0);
}

fn exercise() !void {
    for ([_]u32{ 0x41000000, 0xc1000000, 0xc3000000, 0x45000000 }) |status| {
        try run(status, 0, 0, .normal, 0);
        try clean();
        try require(mock_calls == 30 and Discovery.attempt == 4);
    }
    const failures = [_]anyerror{ error.Unsupported, error.Invalid, error.Device, error.NoData, error.NoData, error.Mutation, error.Guard, error.Guard, error.Method, error.Method, error.Status };
    for (failures, 1..) |expected, mode| {
        for (0..30) |i| {
            if (run(0x41000000, @intCast(mode), @intCast(i), .normal, 0)) |_| return error.MissedFault else |err| {
                if (expected == error.Mutation) {
                    try require(err == error.StatusChanged or err == error.TornPair or err == error.ForeignUnit or err == error.UnitChanged);
                } else {
                    try require(err == expected and mock_calls == i + 1);
                }
            }
            try clean();
        }
    }
    if (run(0, 12, 0, .normal, 0)) |_| {
        return error.MissingMethodAccepted;
    } else |err| try require(err == error.Method and mock_calls == 0);
    try clean();
    for ([_]Discovery.Failure{ .absent, .duplicate, .refused, .wrong, .replaced, .moved }) |fault| {
        for (1..5) |at| {
            const expected_reads: u32 = if (at <= 2) 0 else 30;
            if (run(0x41000000, 0, 0, fault, @intCast(at))) |_| {
                return error.InvalidBindingAccepted;
            } else |err| try require(err == error.LegacyIdentity and mock_calls == expected_reads);
            try clean();
        }
    }
}

test "legacy EFI ABI, 4 clean cases, 330 read faults, null method and 24 discovery failures" {
    try exercise();
}

// Host control: verify the independent callee catches argument mistakes.
// All deliberately malformed calls target only the linked C mock.
test "mock rejects bad self, width, truncated address, count or output pointer" {
    var other: Protocol = undefined;
    for (0..5) |i| {
        mock_reset(0x41000000, 0, 0);
        mock_buffer = .{ .before = 1, .word = 0xffffffff, .after = 2 };
        const status = mock_read(
            if (i == 0) &other else &mock_provider,
            if (i == 1) 3 else 2,
            if (i == 2) 0x401c else 0x10000401c,
            if (i == 3) 0x100000001 else 1,
            if (i == 4) &mock_buffer.after else &mock_buffer.word,
        );
        try require(status == .access_denied and mock_calls == 1 and mock_unexpected == 1);
        try require(mock_buffer.before == 1 and mock_buffer.word == 0xffffffff and mock_buffer.after == 2);
    }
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
    trace("PASS legacy CPU IO mock good=4 faults=330 missing=1 discovery=24 other_calls=0\n");
    asm volatile ("outl %[v], %[port]"
        :
        : [v] "{eax}" (@as(u32, 0x10)),
          [port] "{dx}" (@as(u16, 0xf4)),
    );
    return .success;
}
