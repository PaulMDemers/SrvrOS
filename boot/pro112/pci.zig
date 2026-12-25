// Read-only EFI PCI I/O and GRUB path layout adapted from pro121-handoff/observer.zig.
const std = @import("std");
const efi = std.os.uefi;
const cc = efi.cc;
const Services = efi.tables.BootServices;
const Status = efi.Status;

fn guid(a: u32, b: u16, c: u16, d: [8]u8) efi.Guid {
    return .{ .time_low = a, .time_mid = b, .time_high_and_version = c, .clock_seq_high_and_reserved = d[0], .clock_seq_low = d[1], .node = d[2..8].* };
}
const makeGuid = guid;

// EFI_PCI_IO_PROTOCOL through GetLocation. Only configuration reads and GetLocation
// are called. EFI status is checked before using any output.
pub const Pci = extern struct {
    poll_mem: usize,
    poll_io: usize,
    unused: [4]usize,
    cfg_read: *const fn (*Pci, u32, u32, usize, *u32) callconv(cc) Status,
    cfg_write: usize,
    copy: usize,
    map: usize,
    unmap: usize,
    allocate: usize,
    free: usize,
    flush: usize,
    location: *const fn (*Pci, *usize, *usize, *usize, *usize) callconv(cc) Status,
    pub const guid align(8) = makeGuid(0x4cf5b200, 0x68b8, 0x4ca5, .{ 0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a });
    pub fn cfg(p: *Pci, offset: u32) !u32 {
        var value: u32 = undefined;
        if (p.cfg_read(p, 2, offset, 1, &value) != .success or value == 0xffffffff) return error.PciRead;
        return value;
    }
};
const DevicePath = efi.protocol.DevicePath;
fn nextNode(node: *const DevicePath) *const DevicePath {
    return @ptrCast(@as([*]const u8, @ptrCast(node)) + node.length);
}
fn filePart(node: *const DevicePath, comptime len: usize) ![len]u16 {
    if (node.type != .media or node.subtype != 4 or node.length != 4 + 2 * (len + 1)) return error.ForeignPath;
    const input: *align(1) const [len + 1]u16 = @ptrCast(@as([*]const u8, @ptrCast(node)) + 4);
    if (input[len] != 0) return error.ForeignPath;
    return input[0..len].*;
}
fn isEnd(node: *const DevicePath) bool {
    return node.type == .end and node.subtype == 255 and node.length == 4;
}
const loader_prefix = std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\srvros\\");
const loader_suffix = std.unicode.utf8ToUtf16LeStringLiteral("\\loader\\P112PCI.EFI");
const loader_name = std.unicode.utf8ToUtf16LeStringLiteral("P112PCI.EFI");
const path_len = loader_prefix.len + 16 + loader_suffix.len;

fn sibling(node: *const DevicePath) ![path_len]u16 {
    var path: [path_len]u16 = undefined;
    const dir = path_len - loader_name.len - 1;
    if (node.length == 4 + 2 * (dir + 1)) {
        // GRUB supplies directory and base name in separate media nodes.
        path[0..dir].* = try filePart(node, dir);
        path[dir] = '\\';
        const file = nextNode(node);
        path[dir + 1 ..].* = try filePart(file, loader_name.len);
        if (!isEnd(nextNode(file))) return error.ForeignPath;
    } else {
        path = try filePart(node, path_len);
        if (!isEnd(nextNode(node))) return error.ForeignPath;
    }
    if (!std.mem.startsWith(u16, &path, loader_prefix) or !std.mem.endsWith(u16, &path, loader_suffix)) return error.ForeignPath;
    for (path[loader_prefix.len..][0..16]) |c| {
        if (!(c >= '0' and c <= '9') and !(c >= 'a' and c <= 'f')) return error.ForeignPath;
    }

    return path;
}

// Publish one release-bound record in reserved RAM. No variable, file,
// device memory, driver connection, attribute change or protocol fallback.
const tag align(8) = guid(0xced7ab12, 0x4d5c, 0x4517, .{ 0x82, 0x71, 0xad, 0x77, 0x26, 0x47, 0x3b, 0x88 });
const Sample = extern struct {
    rp: u32 = 0,
    link: u32 = 0,
    command: u32 = 0,
    device: u32 = 0,
    ep_link: u32 = 0,
    final: u32 = 0,
    header: u32 = 0,
    ue: u32 = 0,
    ce: u32 = 0,
    extended: u32 = 0,
};
const Record = extern struct {
    magic: u64 = 0x112bc43600000001,
    address: u64,
    release: u64,
    valid: u64 = 0,
    data: Sample = .{},
};

fn observe(r: anytype, p: anytype) !Sample {
    if (try r.cfg(0) != 0x8c148086 or try r.cfg(8) != 0x060400d5 or
        try r.cfg(0x18) != 0x20200 or try r.cfg(0x40) != 0x01428010) return error.Route;
    var s: Sample = .{};
    s.rp = try r.cfg(0x48);
    s.link = try r.cfg(0x50);
    if (s.link != 0x70110043) return error.Link;
    if (try p.cfg(0) != 0x43a014e4) return error.Identity;
    s.command = try p.cfg(4);
    if (try p.cfg(8) != 0x02800003 or try p.cfg(0x2c) != 0x0134106b or
        try p.cfg(0xac) != 0x20010) return error.Identity;
    s.device = try p.cfg(0xb4);
    s.ep_link = try p.cfg(0xbc);
    // Some firmware only exposes the first 256 bytes. Never infer clear
    // status from unavailable registers, or retry via raw MMIO.
    s.header = p.cfg(0x100) catch 0;
    if (s.header == 0x13c10001) {
        if (p.cfg(0x104)) |ue| {
            if (p.cfg(0x110)) |ce| {
                s.ue = ue;
                s.ce = ce;
                s.extended = 1;
            } else |_| {}
        } else |_| {}
    }
    s.final = try r.cfg(0x48);
    return s;
}

const Pair = extern struct {
    selectors: [3]u32 = @splat(0),
    copies: [2][4]u32 = @splat(@splat(0)),
    complete: u32 = 0,
};
const Extended = extern struct {
    base: Record,
    pair: Pair,
};

fn capture(r: anytype, p: anytype, initial: Sample) !Pair {
    // Check the existing profile, including the inherited Command. Never change it.
    if ((initial.rp != 0x11000e and initial.rp != 0x10000e) or initial.final != initial.rp or
        initial.command != 0x08100006 or initial.device != 0x123c10 or initial.ep_link != 0x10110143 or
        initial.link != 0x70110043 or initial.extended != 1 or initial.header != 0x13c10001 or
        initial.ue != 0x8000 or initial.ce != 0x2000) return error.Profile;
    var result: Pair = .{};
    for (0..3) |i| {
        if (i != 0 and !std.meta.eql(initial, try observe(r, p))) return error.Drift;
        if (try p.cfg(0x10) != 0xa0600004 or try p.cfg(0x14) != 0 or
            try p.cfg(0x68) != 0x44ac09 or try p.cfg(0x108) != 0 or
            try p.cfg(0x10c) != 0x62030 or try p.cfg(0x114) != 0x2000 or
            try p.cfg(0x118) != 0xaf) return error.Layout;
        const selector = try p.cfg(0x80);
        if (selector & 0xfff != 0 or (i != 0 and selector != result.selectors[0])) return error.Selector;
        result.selectors[i] = selector;
        if (i < 2) {
            for ([_]u32{ 0x11c, 0x120, 0x124, 0x128 }, 0..) |offset, j|
                result.copies[i][j] = try p.cfg(offset);
        }
    }
    if (!std.meta.eql(result.copies[0], result.copies[1])) return error.Unstable;
    result.complete = 1;
    return result;
}

fn sample(bs: *Services, comptime with_log: bool, result: *Pair) !Sample {
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &Pci.guid })) orelse return error.NoPci;
    defer bs.freePool(@ptrCast(handles.ptr)) catch {};
    if (handles.len > 1024) return error.TooMany;
    var root: ?*Pci = null;
    var card: ?*Pci = null;
    for (handles) |h| {
        const p = (try bs.openProtocol(Pci, h, .{ .get_protocol = .{} })) orelse return error.NoPci;
        var seg: usize = 0;
        var bus: usize = 0;
        var dev: usize = 0;
        var fun: usize = 0;
        if (p.location(p, &seg, &bus, &dev, &fun) != .success) return error.NoPci;
        if (seg != 0) continue;
        if (bus == 0 and dev == 28 and fun == 2) {
            if (root != null) return error.Duplicate;
            root = p;
        }
        if (bus == 2 and dev == 0 and fun == 0) {
            if (card != null) return error.Duplicate;
            card = p;
        }
    }
    const r = root orelse return error.NoPci;
    const p = card orelse return error.NoPci;
    const initial = try observe(r, p);
    if (with_log) result.* = capture(r, p, initial) catch Pair{};
    return initial;
}

const Clients = @import("clients.zig");
const ClientRecord = extern struct {
    base: Record,
    report: Clients.Report,
    trace: Clients.Trace,
};
pub fn clients() Status {
    publish(.clients) catch return .aborted;
    return .success;
}

fn publish(comptime mode: enum { pci, log, clients }) !void {
    const st = efi.system_table;
    const bs = st.boot_services orelse return error.NoServices;
    if (st.number_of_table_entries > 1024) return error.TooMany;
    for (st.configuration_table[0..st.number_of_table_entries]) |item|
        if (std.meta.eql(item.vendor_guid, tag)) return error.Duplicate;
    var trace: Clients.Trace = .{};
    const baseline = if (mode == .clients) Clients.captureEntry(bs, &trace) else {};
    const image = (try bs.openProtocol(efi.protocol.LoadedImage, efi.handle, .{ .get_protocol = .{} })) orelse return error.NoImage;
    const path = try sibling(image.file_path);
    var release: u64 = 0;
    for (path[loader_prefix.len..][0..16]) |c| release = (release << 4) | (if (c <= '9') c - '0' else c - 'a' + 10);
    if (release == 0) return error.ForeignPath;
    const pages = try bs.allocatePages(.{ .max_address = @ptrFromInt(0x7b7ff000) }, .acpi_memory_nvs, 1);
    errdefer bs.freePages(pages) catch {};
    const rec: *Record = @ptrCast(pages.ptr);
    @memset(@as([*]u8, @ptrCast(rec))[0..4096], 0);
    rec.* = .{ .address = @intFromPtr(rec), .release = release };
    var result: Pair = .{};
    if (mode == .clients) {
        comptime {
            std.debug.assert(@sizeOf(ClientRecord) == 1488);
        }
        rec.magic = 0x112bc43600000009;
        const extended: [*]ClientRecord = @ptrCast(pages.ptr);
        extended[0].report = if (baseline)
            Clients.collect(bs, Pci, observe, rec, &trace, image.device_handle) catch |err| trace.failed(err)
        else |err|
            trace.failed(err);
        extended[0].trace = trace;
        extended[1] = extended[0];
    } else if (sample(bs, mode == .log, &result)) |s| {
        rec.data = s;
        rec.valid = 1;
    } else |_| {}
    if (mode == .log) {
        rec.magic = 0x112bc43600000002;
        const extended: [*]Extended = @ptrCast(pages.ptr);
        extended[0].pair = result;
        extended[1] = extended[0];
    } else if (mode == .pci) {
        const mirror: *Record = @ptrFromInt(@intFromPtr(rec) + @sizeOf(Record));
        mirror.* = rec.*;
    }
    try bs.installConfigurationTable(&tag, rec);
}
pub fn main() Status {
    publish(.pci) catch return .aborted;
    return .success;
}

const Fixture = struct {
    index: usize = 0,
    fail: usize = 99,
    const rows = [_][2]u32{
        .{ 0, 0x8c148086 },    .{ 8, 0x060400d5 },     .{ 0x18, 0x20200 }, .{ 0x40, 0x01428010 },
        .{ 0x48, 0x11000e },   .{ 0x50, 0x70110043 },  .{ 0, 0x43a014e4 }, .{ 4, 0x08100006 },
        .{ 8, 0x02800003 },    .{ 0x2c, 0x0134106b },  .{ 0xac, 0x20010 }, .{ 0xb4, 0x123c10 },
        .{ 0xbc, 0x10110143 }, .{ 0x100, 0x13c10001 }, .{ 0x104, 0x8000 }, .{ 0x110, 0x2000 },
        .{ 0x48, 0x11000e },
    };
    fn cfg(f: *Fixture, offset: u32) !u32 {
        const i = f.index;
        if (i == f.fail) {
            f.index = if (i >= 13 and i <= 15) 16 else i + 1;
            return error.Read;
        }
        try std.testing.expectEqual(rows[i][0], offset);
        f.index += 1;
        return rows[i][1];
    }
};
test "bounded PCI reads and partial AER fail closed" {
    try std.testing.expectEqual(72, @sizeOf(Record));
    try std.testing.expectEqual(48, @offsetOf(Pci, "cfg_read"));
    try std.testing.expectEqual(112, @offsetOf(Pci, "location"));
    var f = Fixture{};
    const s = try observe(&f, &f);
    try std.testing.expect(s.extended == 1 and s.ue == 0x8000 and s.ce == 0x2000 and f.index == 17);
    for (0..17) |i| {
        f = .{ .fail = i };
        if (i >= 13 and i <= 15) {
            const partial = try observe(&f, &f);
            try std.testing.expect(partial.extended == 0 and partial.ue == 0 and partial.ce == 0 and partial.final == s.rp);
        } else {
            try std.testing.expectError(error.Read, observe(&f, &f));
            try std.testing.expectEqual(i + 1, f.index);
        }
    }
}

pub fn paired() Status {
    publish(.log) catch return .aborted;
    return .success;
}

const LogFixture = struct {
    index: usize = 0,
    fail: usize = 99,
    change: usize = 99,
    alternate: bool = false,
    const rows = Fixture.rows ++ [_][2]u32{
        .{ 0x10, 0xa0600004 },  .{ 0x14, 0 },       .{ 0x68, 0x44ac09 },    .{ 0x108, 0 },
        .{ 0x10c, 0x62030 },    .{ 0x114, 0x2000 }, .{ 0x118, 0xaf },       .{ 0x80, 0x18001000 },
        .{ 0x11c, 0x40000001 }, .{ 0x120, 3 },      .{ 0x124, 0xa060043c }, .{ 0x128, 0 },
    };
    fn cfg(f: *LogFixture, offset: u32) !u32 {
        const i = f.index;
        f.index += 1;
        const row = rows[i % rows.len];
        const j = i % rows.len;
        if ((i == f.fail and j >= 13 and j <= 15) or (i == f.change and j == 13)) f.index = i - j + 16;
        try std.testing.expectEqual(row[0], offset);
        if (i == f.fail) return error.Read;
        if (i == f.change) return row[1] ^ (if (offset == 0x80) @as(u32, 0x1000) else 1);
        if (f.alternate and offset == 0x48) return 0x10000e;
        if (f.alternate and offset == 0x80) return 0x18000000;
        return row[1];
    }
    fn run(f: *LogFixture) !Pair {
        return capture(f, f, try observe(f, f));
    }
};
test "two EFI headers bracketed by three selector observations" {
    try std.testing.expectEqual(120, @sizeOf(Extended));
    try std.testing.expectEqual(12, @offsetOf(Pair, "copies"));
    for ([_]bool{ false, true }) |alt| {
        var f = LogFixture{ .alternate = alt };
        const result = try f.run();
        try std.testing.expect(result.complete == 1 and f.index == 83);
        try std.testing.expectEqual(if (alt) @as(u32, 0x18000000) else 0x18001000, result.selectors[2]);
    }
    for (0..83) |i| {
        var f = LogFixture{ .fail = i };
        if (f.run()) |_| return error.AcceptedReadFailure else |_| {}
        f = .{ .change = i };
        if (f.run()) |_| return error.AcceptedMutation else |_| {}
    }
}
