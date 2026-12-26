// Enumerate only firmware metadata. Never obtain a storage interface.
// Block I/O may be installed by ConnectController without a PCI child open.
const std = @import("std");
const efi = std.os.uefi;
const panel = @import("panel.zig");
const Handle = efi.Handle;
const Entry = efi.tables.ProtocolInformationEntry;
const Block = efi.protocol.BlockIo;
const Fs = efi.protocol.SimpleFileSystem;
const max_paths = 64;
const max_media = 32;
const max_entries = 512;
const max_protocols = 512;
const disk = id(0xce345171, 0xba0b, 0x11d2, .{ 0x8e, 0x4f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b });
const info = id(0xd432a67f, 0x14dc, 0x484b, .{ 0xb3, 0xbb, 0x3f, 0x02, 0x91, 0x84, 0x93, 0x27 });
// These two interfaces accompany Block I/O at 0x295e in the captured driver.
const extra_a = id(0x19931cd1, 0xffa4, 0x4f49, .{ 0xb8, 0xf3, 0xbd, 0xc2, 0x87, 0x01, 0xde, 0x0b });
const split_io = id(0x5b27263b, 0x9083, 0x415e, .{ 0x88, 0x9e, 0x64, 0x32, 0xca, 0xa9, 0xb8, 0x13 });
fn id(a: u32, b: u16, c: u16, d: [8]u8) efi.Guid {
    return .{ .time_low = a, .time_mid = b, .time_high_and_version = c, .clock_seq_high_and_reserved = d[0], .clock_seq_low = d[1], .node = d[2..8].* };
}

pub const Report = extern struct {
    scanned: u8 = 0,
    media: u8 = 0,
    descendants: u8 = 0,
    disk: u8 = 0,
    fs: u8 = 0,
    info: u8 = 0,
    paired: u8 = 0,
    split: u8 = 0,
    block_users: u16 = 0,
    disk_users: u16 = 0,
    fs_users: u16 = 0,
    other_users: u16 = 0,
    drivers: u16 = 0,
    children: u16 = 0,
    exclusive: u16 = 0,
    shared: u16 = 0,
    agents: u16 = 0,
    anonymous: u16 = 0,
    passes: u16 = 0,
    split_users: u16 = 0,
    split_drivers: u16 = 0,
    split_anonymous: u16 = 0,
};
// Capture only the failing record. A path in the enumeration phase
// might belong to unrelated media and has not yet been attributed.
pub const Site = struct { h: Handle, id: efi.Guid, pass: u8, role: enum { controller, path, matched }, index: usize = 0 };
pub var site: Site = undefined;
fn name(g: efi.Guid) []const u8 {
    if (g.eql(efi.protocol.DevicePath.guid)) return "DevicePath";
    if (g.eql(Block.guid)) return "BlockIO";
    if (g.eql(Fs.guid)) return "SimpleFS";
    if (g.eql(disk)) return "DiskIO";
    if (g.eql(info)) return "DiskInfo";
    if (g.eql(extra_a)) return "Extra";
    if (g.eql(split_io)) return "SplitIO";
    return "Other";
}
pub fn describe(buf: []u8, s: Site, list: []const Entry, me: Handle, boot: ?Handle, prior: ?[]const Entry) []const u8 {
    var hits: usize = 0;
    var first_bad: ?usize = null;
    var unchanged = if (prior == null) false else prior.?.len == list.len;
    for (list, 0..) |e, i| {
        if (e.agent_handle == me) hits += 1;
        if (first_bad == null and (e.agent_handle == me or e.open_count == 0)) first_bad = i;
        if (unchanged and !std.meta.eql(e, prior.?[i])) unchanged = false;
    }
    const i = first_bad orelse return "";
    const e = list[i];
    const controller: []const u8 = if (e.controller_handle == null) "none" else if (e.controller_handle == s.h) "same" else "other";
    const origin: []const u8 = if (boot == null) "?" else if (boot == s.h) "yes" else "no";
    const baseline: []const u8 = if (prior == null) "n/a" else if (unchanged) "same" else "changed";
    return std.fmt.bufPrint(buf, "pass={d} {s}#{d} boot={s} {s} id={x:0>8}\r\n" ++
        "row={d}/{d} self={d} selfRows={d} mode={d} opens={d}\r\n" ++
        "controller={s} baseline={s}", .{ s.pass, @tagName(s.role), s.index, origin, name(s.id), s.id.time_low, i + 1, list.len, @intFromBool(e.agent_handle == me), hits, @intFromEnum(e.attributes), e.open_count, controller, baseline }) catch "media detail unavailable";
}

// The order of BlockIo handles is bound to this invocation. A record
// on a different handle is never evidence for the same list position.
const PathLists = struct {
    handles: [max_paths]Handle = undefined,
    ends: [max_paths]usize = undefined,
    entries: [max_entries]Entry = undefined,
    count: usize = 0,

    fn list(self: *const PathLists, h: Handle, index: usize) ![]const Entry {
        if (index == 0 or index > self.count or self.handles[index - 1] != h) return error.PathIdentity;
        const start = if (index == 1) 0 else self.ends[index - 2];
        return self.entries[start..self.ends[index - 1]];
    }

    fn order(self: *const PathLists, handles: []const Handle) !void {
        if (self.count == 0 or !std.mem.eql(Handle, self.handles[0..self.count], handles)) return error.PathOrder;
    }
};
var baseline_paths: PathLists = .{};
var latest: [128]Entry = undefined;

pub fn initialPath(s: Site) ![]const Entry {
    return baseline_paths.list(s.h, s.index);
}

// Take the first snapshot before PCI inventory. Re-read only open
// metadata at the final check. No BlockIo interface or method is used.
pub fn checkPaths(bs: *efi.tables.BootServices, comptime get: anytype, comptime initial: bool) !void {
    const b = &baseline_paths;
    if (initial) b.count = 0;
    const list = (try bs.locateHandleBuffer(.{ .by_protocol = &Block.guid })) orelse return error.NoBlock;
    defer bs.freePool(@ptrCast(list.ptr)) catch {};
    if (list.len == 0 or list.len > max_paths) return error.BlockLimit;
    if (!initial) try b.order(list);
    var used: usize = 0;
    for (list, 0..) |h, i| {
        if (initial) {
            for (list[0..i]) |prev| if (prev == h) return error.Duplicate;
            b.handles[i] = h;
            used += try get(bs, h, &efi.protocol.DevicePath.guid, b.entries[used..]);
            b.ends[i] = used;
        } else {
            const prior = try b.list(h, i + 1);
            const n = try get(bs, h, &efi.protocol.DevicePath.guid, &latest);
            if (n != prior.len) return error.PathDrift;
            for (prior, latest[0..n]) |a, c| if (!std.meta.eql(a, c)) return error.PathDrift;
        }
    }
    if (initial) b.count = list.len;
}

const Record = struct { handle: Handle, guid: efi.Guid, end: usize };
const Snapshot = struct {
    root: panel.Path,
    handles: [max_paths]Handle,
    paths: [max_paths]panel.Path,
    records: [max_protocols]Record,
    entries: [max_entries]Entry,
    count: usize,
    used: usize,
    report: Report,

    fn add(self: *Snapshot, h: Handle, g: efi.Guid, list: []const Entry) !void {
        if (self.count == max_protocols or list.len > max_entries - self.used) return error.ClientLimit;
        const r = &self.report;
        if (g.eql(disk)) r.disk += 1;
        if (g.eql(info)) r.info += 1;
        if (g.eql(Fs.guid)) r.fs += 1;
        if (g.eql(split_io)) r.split += 1;
        for (list) |e| {
            // A subset of "other". The method pair at 1ec3/1f6f can
            // separate submission from status checks. Never obtain it.
            if (g.eql(split_io)) {
                r.split_users += 1;
                if (e.attributes == .by_driver or e.attributes == .by_driver_exclusive) r.split_drivers += 1;
                if (e.agent_handle == null) r.split_anonymous += 1;
            }
            if (e.open_count == 0) return error.BadClient;
            if (g.eql(Block.guid)) r.block_users += 1 else if (g.eql(disk)) r.disk_users += 1 else if (g.eql(Fs.guid)) r.fs_users += 1 else r.other_users += 1;
            switch (e.attributes) {
                .by_driver, .by_driver_exclusive => r.drivers += 1,
                .by_child_controller => r.children += 1,
                .exclusive => r.exclusive += 1,
                .by_handle_protocol, .get_protocol, .test_protocol => r.shared += 1,
                else => return error.BadClient,
            }
            if (e.agent_handle) |agent| {
                for (self.entries[0..self.used]) |prev| {
                    if (prev.agent_handle == agent) break;
                } else r.agents += 1;
            } else r.anonymous += 1;
            self.entries[self.used] = e;
            self.used += 1;
        }
        self.records[self.count] = .{ .handle = h, .guid = g, .end = self.used };
        self.count += 1;
    }

    fn classify(self: *Snapshot) !void {
        const r = &self.report;
        for (self.paths[0..r.scanned], 0..) |*p, i| {
            if (!self.root.prefix(p)) continue;
            if (r.media == max_media) return error.MediaLimit;
            r.media += 1;
            var deeper = false;
            for (self.paths[0..r.scanned], 0..) |*q, j| {
                if (i == j or !self.root.prefix(q)) continue;
                if (std.mem.eql(u8, p.body(), q.body())) return error.DuplicatePath;
                if (q.prefix(p)) deeper = true;
            }
            if (deeper) r.descendants += 1;
        }
        if (r.media != r.descendants + 1) return error.MediaRoot;
    }

    fn read(self: *Snapshot, bs: *efi.tables.BootServices, h: Handle, scratch: anytype, comptime get: anytype, comptime compare: anytype) !void {
        self.count = 0;
        self.used = 0;
        self.report = .{};
        self.root = .{};
        const pass: u8 = if (self == &first) 1 else 2;
        site = .{ .h = h, .id = efi.protocol.DevicePath.guid, .pass = pass, .role = .controller };
        try panel.devicePath(bs, h, &self.root, get, compare);
        const list = (try bs.locateHandleBuffer(.{ .by_protocol = &Block.guid })) orelse return error.NoBlock;
        defer bs.freePool(@ptrCast(list.ptr)) catch {};
        if (list.len == 0 or list.len > max_paths) return error.BlockLimit;
        try baseline_paths.order(list);
        self.report.scanned = @intCast(list.len);
        for (list, 0..) |child, i| {
            for (list[0..i]) |old| if (old == child) return error.Duplicate;
            self.handles[i] = child;
            self.paths[i] = .{};
            site = .{ .h = child, .id = efi.protocol.DevicePath.guid, .pass = pass, .role = .path, .index = i + 1 };
            try panel.devicePath(bs, child, &self.paths[i], get, compare);
        }
        try self.classify();
        for (list, 0..) |child, i| {
            if (!self.root.prefix(&self.paths[i])) continue;
            try scratch.read(bs, child);
            var start: usize = 0;
            var flags: u8 = 0;
            for (scratch.ids[0..scratch.count], scratch.ends[0..scratch.count]) |g, end| {
                const clients = scratch.entries[start..end];
                site = .{ .h = child, .id = g, .pass = pass, .role = .matched, .index = i + 1 };
                _ = try compare(clients, clients, efi.handle);
                if (g.eql(Block.guid)) flags |= 1;
                if (g.eql(extra_a)) flags |= 2;
                if (g.eql(split_io)) flags |= 4;
                try self.add(child, g, clients);
                start = end;
            }
            if (flags & 1 == 0) return error.MediaDrift;
            if (flags == 7) self.report.paired += 1;
        }
    }
};
var first: Snapshot = undefined;
var second: Snapshot = undefined;

fn agree(a: *const Snapshot, b: *const Snapshot) !Report {
    var r = a.report;
    if (!std.meta.eql(r, b.report) or a.count != b.count or a.used != b.used or !std.meta.eql(a.root, b.root) or
        !std.mem.eql(Handle, a.handles[0..r.scanned], b.handles[0..r.scanned])) return error.MediaDrift;
    for (a.paths[0..r.scanned], b.paths[0..r.scanned]) |*x, *y| if (!std.meta.eql(x.*, y.*)) return error.MediaDrift;
    for (a.records[0..a.count], b.records[0..b.count]) |x, y| if (!std.meta.eql(x, y)) return error.MediaDrift;
    for (a.entries[0..a.used], b.entries[0..b.used]) |x, y| if (!std.meta.eql(x, y)) return error.MediaDrift;
    r.passes = 2;
    return r;
}
pub fn capture(bs: *efi.tables.BootServices, h: Handle, scratch: anytype, comptime get: anytype, comptime compare: anytype) !Report {
    try first.read(bs, h, scratch, get, compare);
    try second.read(bs, h, scratch, get, compare);
    return agree(&first, &second);
}

test "unique physical path, nested partitions, unrelated disk and raw client drift" {
    first.root = .{ .len = 1 };
    first.root.raw[0] = 1;
    first.count = 0;
    first.used = 0;
    first.report = .{ .scanned = 3 };
    for (0..3) |i| {
        first.handles[i] = @ptrFromInt(0x1000 + i * 8);
        first.paths[i] = .{ .len = i + 2 };
        first.paths[i].raw[0] = if (i == 2) 2 else 1;
    }
    try first.classify();
    try std.testing.expectEqual(@as(u16, 2), first.report.media);
    const e = Entry{ .agent_handle = first.handles[1], .controller_handle = first.handles[0], .attributes = .by_driver, .open_count = 1 };
    try first.add(first.handles[0], Block.guid, &.{e});
    try first.add(first.handles[0], disk, &.{e});
    try first.add(first.handles[0], split_io, &.{e});
    second = first;
    const r = try agree(&first, &second);
    try std.testing.expect(r.passes == 2 and r.agents == 1 and r.drivers == 3 and r.descendants == 1 and r.split == 1 and r.split_users == 1 and r.split_drivers == 1);
    second.entries[0].open_count += 1;
    try std.testing.expectError(error.MediaDrift, agree(&first, &second));
    second = first;
    second.entries[1].agent_handle = first.handles[0];
    try std.testing.expectError(error.MediaDrift, agree(&first, &second));
    second = first;
    second.records[0].end = 0;
    try std.testing.expectError(error.MediaDrift, agree(&first, &second));
    second = first;
    second.paths[1].raw[1] = 3;
    try std.testing.expectError(error.MediaDrift, agree(&first, &second));
    second.report = .{ .scanned = 3 };
    try std.testing.expectError(error.MediaRoot, second.classify());
    second.paths[1] = second.paths[0];
    second.report = .{ .scanned = 3 };
    try std.testing.expectError(error.DuplicatePath, second.classify());
    second.used = max_entries;
    try std.testing.expectError(error.ClientLimit, second.add(first.handles[0], disk, &.{e}));
}

test "block path baselines reject reordered, missing and substituted handles" {
    const a: Handle = @ptrFromInt(0x1000);
    const b: Handle = @ptrFromInt(0x2000);
    var saved: PathLists = .{};
    try std.testing.expectError(error.PathOrder, saved.order(&.{}));
    saved.handles[0] = a;
    saved.handles[1] = b;
    saved.ends[0] = 0;
    saved.ends[1] = 2;
    saved.count = 2;
    try saved.order(&.{ a, b });
    try std.testing.expect((try saved.list(a, 1)).len == 0);
    try std.testing.expect((try saved.list(b, 2)).len == 2);
    try std.testing.expectError(error.PathOrder, saved.order(&.{ b, a }));
    try std.testing.expectError(error.PathOrder, saved.order(&.{a}));
    try std.testing.expectError(error.PathIdentity, saved.list(b, 1));
    try std.testing.expectError(error.PathIdentity, saved.list(a, 0));
    try std.testing.expectError(error.PathIdentity, saved.list(a, 3));
}
