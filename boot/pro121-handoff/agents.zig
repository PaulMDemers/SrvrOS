// Adapted from Pro11,2 clients.zig at e14e3f7e7. Pre-Limine observation only.
// PCI I/O clients before Limine. Never disconnect another driver or
// request exclusive access. Keep firmware pointers out of the handoff.
const std = @import("std");
const efi = std.os.uefi;
const Services = efi.tables.BootServices;
const Entry = efi.tables.ProtocolInformationEntry;
const Handle = efi.Handle;
const Counts = extern struct {
    present: u32 = 0,
    entries: u32 = 0,
    opens: u32 = 0,
    modes: u32 = 0,
};
const Snapshot = struct {
    handle: Handle,
    first: usize,
    count: usize,
    rid: u16,
};
// Bounded storage in the EFI image, never the loader's stack or the NVS page.
var snapshots: [128]Snapshot = undefined;
var records: [512]Entry = undefined;
// An installed protocol can have zero consumers and a NULL entry buffer.
// Use the exact firmware ABI with a nullable output for this case.
pub fn get(bs: *Services, h: Handle, id: *const efi.Guid, dest: []Entry) !usize {
    const read: *const fn (Handle, *const efi.Guid, *?[*]Entry, *usize) callconv(efi.cc) efi.Status =
        @ptrCast(bs._openProtocolInformation);
    var ptr: ?[*]Entry = null;
    var count: usize = 0;
    if (read(h, id, &ptr, &count) != .success) return error.Information;
    if (ptr) |buffer| {
        defer bs.freePool(@ptrCast(buffer)) catch {};
        if (count > dest.len or count > 128) return error.Limit;
        @memcpy(dest[0..count], buffer[0..count]);
    } else if (count != 0) return error.NoBuffer;
    return count;
}

fn summarize(entries: []const Entry, self: Handle) !Counts {
    return countEntries(entries, self, null);
}

// The only optional row is the already verified DevicePath record.
// Keep the record in every total, including open-count overflow checks.
fn countEntries(entries: []const Entry, self: Handle, passive: ?usize) !Counts {
    var result: Counts = .{ .present = 1, .entries = @intCast(entries.len) };
    for (entries, 0..) |e, i| {
        if ((e.agent_handle == self and passive != i) or e.open_count == 0) return error.UnexpectedClient;
        switch (e.attributes) {
            .by_driver, .by_driver_exclusive, .exclusive, .by_child_controller => if (e.agent_handle == null) return error.NoAgent,
            .get_protocol, .by_handle_protocol, .test_protocol => {},
            else => return error.Mode,
        }
        result.modes |= @intFromEnum(e.attributes);
        result.opens = try std.math.add(u32, result.opens, e.open_count);
    }
    return result;
}

fn same(before: []const Entry, after: []const Entry) bool {
    if (before.len != after.len) return false;
    for (before, after) |a, b| if (!std.meta.eql(a, b)) return false;
    return true;
}

fn compare(before: []const Entry, after: []const Entry, self: Handle) !Counts {
    if (!same(before, after)) return error.Drift;
    return summarize(after, self);
}

fn driver(e: Entry) bool {
    return e.attributes == .by_driver or e.attributes == .by_driver_exclusive;
}

fn manages(e: Entry) bool {
    return driver(e) or e.attributes == .by_child_controller or e.attributes == .exclusive;
}
const ChildSnapshot = struct {
    ids: [64]efi.Guid = undefined,
    ends: [64]usize = undefined,
    entries: [256]Entry = undefined,
    count: usize = 0,

    fn add(self: *ChildSnapshot, id: efi.Guid, end: usize) !void {
        if (self.count >= self.ids.len or end > self.entries.len or end < self.used() or end - self.used() > 128)
            return error.Limit;
        for (self.ids[0..self.count]) |previous| if (previous.eql(id)) return error.Duplicate;
        self.ids[self.count] = id;
        self.ends[self.count] = end;
        self.count += 1;
    }

    fn used(self: *const ChildSnapshot) usize {
        return if (self.count == 0) 0 else self.ends[self.count - 1];
    }

    pub fn read(self: *ChildSnapshot, bs: *Services, child: Handle) !void {
        self.count = 0;
        // Check both levels of the firmware output before building a slice.
        const enumerate: *const fn (Handle, *?[*]?*const efi.Guid, *usize) callconv(efi.cc) efi.Status =
            @ptrCast(bs._protocolsPerHandle);
        var ptr: ?[*]?*const efi.Guid = null;
        var count: usize = 0;
        if (enumerate(child, &ptr, &count) != .success) return error.Protocols;
        const list = ptr orelse return error.NoBuffer;
        defer bs.freePool(@ptrCast(list)) catch {};
        if (count == 0 or count > self.ids.len) return error.Limit;
        for (list[0..count]) |item| {
            const id align(8) = (item orelse return error.NoGuid).*;
            const start = self.used();
            const n = try get(bs, child, &id, self.entries[start..]);
            try self.add(id, start + n);
        }
    }
};
var child_before: ChildSnapshot = .{};
var child_after: ChildSnapshot = .{};

// Independent pre-PCI evidence for the image's boot handle. A passive
// boot path must agree with both snapshots. Never infer ownership.
pub var boot_device: ?Handle = null;
var initial_boot: ChildSnapshot = .{};
var boot_read = false;
var detail_buffer: [200]u8 = undefined;
pub var media_detail: []const u8 = "";
const media = @import("storage_clients.zig");

pub fn beginMedia(bs: *Services) !void {
    media_detail = "";
    boot_read = false;
    try media.checkPaths(bs, get, true);
    try media.beginInventory(bs, &child_before);
    const h = boot_device orelse return;
    initial_boot.read(bs, h) catch return;
    boot_read = true;
}

pub fn recheckInventory(bs: *Services) !void {
    try media.recheckInventory(bs, &child_before);
}

fn initialList(h: Handle, g: efi.Guid) ?[]const Entry {
    if (!boot_read or boot_device != h) return null;
    var start: usize = 0;
    for (initial_boot.ids[0..initial_boot.count], initial_boot.ends[0..initial_boot.count]) |id, end| {
        if (g.eql(id)) return initial_boot.entries[start..end];
        start = end;
    }
    return null;
}

fn blockPath(s: media.Site) bool {
    return (s.role == .path or s.role == .matched) and s.id.eql(efi.protocol.DevicePath.guid);
}

// A distinct observer must not turn previously refused launcher records
// into arbitrary authorized clients. Only passive path and BlockIO rows
// are explained by the observed GRUB pattern. Retain them in all totals.
fn checkLauncher(s: media.Site, rows: []const Entry, parent: ?Handle) !void {
    if (s.role != .matched) return;
    const caller = parent orelse return error.NoParent;
    var seen = false;
    for (rows) |e| {
        if (e.agent_handle != caller) continue;
        if (seen or (!blockPath(s) and !s.id.eql(efi.protocol.BlockIo.guid)) or
            e.attributes != .get_protocol or e.controller_handle != null or e.open_count == 0) return error.LauncherClient;
        seen = true;
    }
}

fn checkedMedia(s: media.Site, prior: ?[]const Entry, before: []const Entry, after: []const Entry, self: Handle) !Counts {
    if (@hasDecl(@import("root"), "separate_observer")) try checkLauncher(s, after, media.parent);
    if (!blockPath(s)) return compare(before, after, self);
    const saved = prior orelse return error.PathIdentity;
    if (!same(before, after) or !same(saved, before)) return error.PathDrift;
    var passive: ?usize = null;
    for (after, 0..) |e, i| {
        if (e.agent_handle != self) continue;
        // OpenCount is a tally, not a permission. The exact positive
        // value and every other field must survive all comparisons.
        if (boot_device == null or passive != null or e.attributes != .get_protocol or
            e.controller_handle != null or e.open_count == 0) return error.UnexpectedClient;
        if (s.h == boot_device) {
            const boot_path = initialList(s.h, s.id) orelse return error.BootPathMissing;
            if (!same(boot_path, saved)) return error.BootPathDrift;
        }
        passive = i;
    }
    return countEntries(after, self, passive);
}

// Only report counts and relationships. No handles or path bytes.
fn pathChange(s: media.Site, saved: []const Entry, now: []const Entry, self: Handle) []const u8 {
    var i: usize = 0;
    while (i < @min(saved.len, now.len) and std.meta.eql(saved[i], now[i])) : (i += 1) {}
    const boot: []const u8 = if (boot_device == null) "?" else if (s.h == boot_device) "yes" else "no";
    const first = std.fmt.bufPrint(&detail_buffer, "pass={d} {s}#{d} boot={s} DevicePath\r\nrows={d}->{d} first={d}", .{ s.pass, @tagName(s.role), s.index, boot, saved.len, now.len, i + 1 }) catch return "";
    if (i == saved.len or i == now.len) return first;
    const a = saved[i];
    const b = now[i];
    const rest = std.fmt.bufPrint(detail_buffer[first.len..], "\r\nself={d}->{d} opens={d}->{d} mode={d}->{d}\r\nagentChanged={d} controllerChanged={d}", .{ @intFromBool(a.agent_handle == self), @intFromBool(b.agent_handle == self), a.open_count, b.open_count, @intFromEnum(a.attributes), @intFromEnum(b.attributes), @intFromBool(a.agent_handle != b.agent_handle), @intFromBool(a.controller_handle != b.controller_handle) }) catch return first;
    return detail_buffer[0 .. first.len + rest.len];
}

pub fn mediaCompare(before: []const Entry, after: []const Entry, self: Handle) !Counts {
    const s = media.site;
    const prior = if (blockPath(s)) try media.initialPath(s) else if (s.role == .matched and media.early.count != 0) media.early.find(s.h, s.id) else initialList(s.h, s.id);
    return checkedMedia(s, prior, before, after, self) catch |err| {
        if (err == error.UnexpectedClient) {
            media_detail = media.describe(&detail_buffer, s, after, self, boot_device, prior);
            if (s.role == .matched and media_detail.len != 0) {
                const extra = media.refusalContext(detail_buffer[media_detail.len..], self);
                media_detail = detail_buffer[0 .. media_detail.len + extra.len];
            }
        } else if (err == error.PathDrift and prior != null) {
            media_detail = if (!same(prior.?, before)) pathChange(s, prior.?, before, self) else pathChange(s, before, after, self);
        } else if (err == error.BootPathDrift) {
            if (initialList(s.h, s.id)) |initial| media_detail = pathChange(s, initial, after, self);
        }
        return err;
    };
}

pub const routes = @import("routes.zig");
const Pci = @import("observer.zig").Pci;
const selected = [_]u16{ 0x10, 0x18, 0xd8 };
const ids = [_]u32{ 0x162b8086, 0x160c8086, 0x9ca08086 };
const gop = efi.protocol.GraphicsOutput.guid;
const Row = extern struct {
    id: u32 = 0,
    command: u32 = 0,
    pci: Counts = .{},
    drivers: u32 = 0,
    children: u32 = 0,
    exclusive: u32 = 0,
    shared: u32 = 0,
    other_protocols: u32 = 0,
    other_entries: u32 = 0,
    other_managers: u32 = 0,
    gop_handles: u32 = 0,
    gop_entries: u32 = 0,
    gop_managers: u32 = 0,
};
const Report = extern struct {
    magic: u32 = 0x31414750,
    checked: u32 = 0,
    released: u32 = 0,
    gops: u32 = 0,
    rows: [3]Row = @splat(.{}),
};
var report: Report = .{};
var scratch: [128]Entry = undefined;
comptime {
    if (@sizeOf(Report) != 208) @compileError("client report layout");
}
fn clients(s: Snapshot) []const Entry {
    return records[s.first..][0..s.count];
}
fn classify(row: *Row, s: Snapshot, all: []const Snapshot) !void {
    for (clients(s)) |e| {
        if (driver(e)) row.drivers += 1;
        if (e.attributes == .exclusive or e.attributes == .by_driver_exclusive) row.exclusive += 1;
        if (e.attributes == .by_child_controller) {
            if (e.controller_handle == null or e.controller_handle == s.handle) return error.InvalidChild;
            row.children += 1;
        }
        if (!manages(e)) continue;
        for (all) |other| {
            for (selected, 0..) |rid, bit| {
                if (other.rid != rid or other.rid == s.rid) continue;
                for (clients(other)) |peer| {
                    if (manages(peer) and e.agent_handle == peer.agent_handle)
                        row.shared |= @as(u32, 1) << @intCast(bit);
                }
            }
        }
    }
}

// Do not open any of these protocols. Compare both the GUID sequence and
// the actual agent/controller tuples, even when the aggregate counts agree.
fn interfaces(bs: *Services, h: Handle, row: *Row, parent: ?Snapshot) !void {
    const a = &child_before;
    const b = &child_after;
    try a.read(bs, h);
    try b.read(bs, h);
    if (a.count != b.count) return error.Drift;
    var pos: usize = 0;
    var saw_pci = false;
    for (a.ids[0..a.count], 0..) |id, i| {
        const end = a.ends[i];
        if (!id.eql(b.ids[i]) or end != b.ends[i]) return error.Drift;
        const entries = a.entries[pos..end];
        const counts = if (relay and id.eql(gop)) blk: {
            _ = try GopAudit.check(h, entries, "child");
            break :blk try GopAudit.checkedCounts(entries, b.entries[pos..end], efi.handle);
        } else try compare(entries, b.entries[pos..end], efi.handle);
        pos = end;
        if (id.eql(Pci.guid)) {
            _ = try compare(entries, clients(parent orelse return error.PciChild), efi.handle);
            saw_pci = true;
            continue;
        }
        var managers: u32 = 0;
        for (entries) |e| {
            if (manages(e)) managers += 1;
        }
        if (id.eql(gop)) {
            row.gop_handles += 1;
            row.gop_entries += counts.entries;
            row.gop_managers += managers;
        } else {
            row.other_protocols += 1;
            row.other_entries += counts.entries;
            row.other_managers += managers;
        }
    }
    if (saw_pci != (parent != null)) return error.Drift;
}

fn location(bs: *Services, h: Handle, synthetic: bool, index: usize) !u16 {
    const p = (try bs.openProtocol(Pci, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.NoPci;
    var closed = false;
    errdefer if (!closed) bs.closeProtocol(h, Pci, efi.handle, null) catch {};
    var seg: usize = 0;
    var bus: usize = 0;
    var dev: usize = 0;
    var fun: usize = 0;
    if (p.location(p, &seg, &bus, &dev, &fun) != .success or seg != 0 or bus > 255 or dev > 31 or fun > 7) return error.Route;
    const rid: u16 = @intCast(bus << 8 | dev << 3 | fun);
    const id = p.cfg(0) catch blk: {
        routes.idReadFailed(index);
        break :blk 0xffffffff;
    };
    const cr = if (id & 0xffff == 0xffff) 0xffffffff else p.cfg(8) catch 0xffffffff;
    routes.inventory(index, rid, id, cr);
    for (selected, 0..) |target, i| {
        if (target != rid) continue;
        if (!synthetic and id != ids[i]) return error.ForeignDevice;
        const command = (try p.cfg(4)) & 0xffff;
        if (id == 0 or id == 0xffffffff or command == 0xffff) return error.ForeignDevice;
        report.rows[i].id = id;
        report.rows[i].command = command;
    }
    closed = true;
    try bs.closeProtocol(h, Pci, efi.handle, null);
    report.released += 1;
    return rid;
}

// Only the photo-stop relay can recognize an inherited, passive GOP open.
// Keep an independent copy from before PCI and LoadedImage enumeration.
// Never infer ownership from a matching image handle.
const relay = @hasDecl(@import("root"), "grub_report");
const GopAudit = struct {
    handle: Handle,
    list: [128]Entry,
    count: usize,

    var saved: [4]GopAudit = undefined;
    var used: usize = 0;

    fn begin(bs: *Services) !void {
        used = 0;
        const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &gop })) orelse return error.NoGop;
        defer bs.freePool(@ptrCast(handles.ptr)) catch {};
        if (handles.len == 0 or handles.len > saved.len) return error.OutputLimit;
        for (handles, 0..) |h, i| {
            @import("provider_progress.zig").output(i);
            routes.step = "initial GOP clients";
            for (handles[0..i]) |old| if (h == old) return error.Duplicate;
            const s = &saved[i];
            s.handle = h;
            s.count = try get(bs, h, &gop, &s.list);
            _ = try passive(s.list[0..s.count], efi.handle);
        }
        used = handles.len;
        routes.step = "PCI inventory";
    }

    fn passive(list: []const Entry, me: Handle) !bool {
        for (list) |e| {
            if (e.agent_handle != me) continue;
            if (list.len != 1 or e.open_count != 1 or e.attributes != .get_protocol) return error.UnexpectedClient;
            if (e.controller_handle != null) return error.PassiveController;
            return true;
        }
        _ = try summarize(list, me);
        return false;
    }

    pub fn verify(bs: *Services, handles: []const Handle, comptime stage: []const u8) !void {
        if (handles.len != used) return error.Drift;
        for (handles, 0..) |h, i| {
            @import("provider_progress.zig").output(i);
            routes.step = stage;
            if (h != saved[i].handle) return error.Drift;
            const n = try get(bs, h, &gop, &scratch);
            _ = try check(h, scratch[0..n], stage);
        }
    }

    pub fn check(h: Handle, now: []const Entry, stage: []const u8) !bool {
        for (saved[0..used]) |*s| {
            if (h != s.handle) continue;
            const initial = s.list[0..s.count];
            if (!same(initial, now)) {
                routes.describeDrift(initial, now, stage);
                return error.Drift;
            }
            return passive(initial, efi.handle);
        }
        return error.Drift;
    }

    // Keep the entry visible in counts. All non-GOP callers retain compare().
    pub fn checkedCounts(before: []const Entry, after: []const Entry, me: Handle) !Counts {
        if (!same(before, after)) return error.Drift;
        if (try passive(before, me))
            return .{ .present = 1, .entries = 1, .opens = before[0].open_count, .modes = @intFromEnum(before[0].attributes) };
        return summarize(after, me);
    }
};

pub fn capture(bs: *Services, synthetic: bool) !void {
    report = .{};
    routes.reset();
    if (@hasDecl(@import("root"), "wake_survey")) {
        routes.step = "initial block path clients";
        try beginMedia(bs);
    }
    if (relay) {
        try GopAudit.begin(bs);
        @import("provider_progress.zig").show("01  Observer entered - PCI inventory");
    }
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &Pci.guid })) orelse return error.NoPci;
    defer bs.freePool(@ptrCast(handles.ptr)) catch {};
    if (handles.len == 0 or handles.len > snapshots.len) return error.Limit;
    const devices = snapshots[0..handles.len];
    var used: usize = 0;
    for (handles, 0..) |h, i| {
        for (handles[0..i]) |old| if (old == h) return error.Duplicate;
        const n = try get(bs, h, &Pci.guid, records[used..]);
        _ = try summarize(records[used..][0..n], efi.handle);
        devices[i] = .{ .handle = h, .first = used, .count = n, .rid = 0 };
        used += n;
    }
    for (devices, 0..) |*s, i| {
        s.rid = try location(bs, s.handle, synthetic, i);
        for (clients(s.*)) |e| {
            if (driver(e)) routes.countDriver(i);
        }
        for (devices[0..i]) |old| if (old.rid == s.rid) return error.Duplicate;
    }
    if (try bs.locateHandleBuffer(.{ .by_protocol = &efi.protocol.GraphicsOutput.guid })) |list| {
        defer bs.freePool(@ptrCast(list.ptr)) catch {};
        if (list.len > 128) return error.Limit;
        report.gops = @intCast(list.len);
        if (@hasDecl(@import("root"), "pci_inventory_only")) {
            if (list.len == 0 or list.len > 4) return error.OutputLimit;
            for (list, 0..) |h, i| {
                for (list[0..i]) |other| if (h == other) return error.Duplicate;
            }
            routes.pciOnly();
        } else {
            routes.trace(bs, devices, list, clients, get, compare, if (relay) GopAudit else void) catch |err| {
                // A photo trial must retain the original error and failing step.
                if (@hasDecl(@import("root"), "hold_failure")) return err;
                if (!routes.decline(err)) return err;
                @import("provider_progress.zig").show("SKIP  Provider lookup declined - PCI only");
            };
        }
        if (@hasDecl(@import("root"), "wake_survey")) try routes.storageSurvey(bs, devices, clients, get, compare, &child_before, mediaCompare);
        @import("provider_progress.zig").show("06  Rechecking outputs and PCI clients");
        try routes.confirm(bs, list);
        if (relay) try GopAudit.verify(bs, list, "final");
        routes.step = "client recheck";
    } else return error.NoGop;
    for (devices) |s| {
        for (selected, 0..) |target, i| {
            if (target != s.rid) continue;
            const row = &report.rows[i];
            row.pci = try summarize(clients(s), efi.handle);
            try classify(row, s, devices);
            try interfaces(bs, s.handle, row, s);
            if (row.children > 16) return error.Limit;
            for (clients(s), 0..) |e, j| {
                if (e.attributes != .by_child_controller) continue;
                for (clients(s)[0..j]) |prev| {
                    if (prev.attributes == .by_child_controller and prev.controller_handle == e.controller_handle) break;
                } else try interfaces(bs, e.controller_handle.?, row, null);
            }
        }
    }
    const again = (try bs.locateHandleBuffer(.{ .by_protocol = &Pci.guid })) orelse return error.NoPci;
    defer bs.freePool(@ptrCast(again.ptr)) catch {};
    if (!std.mem.eql(Handle, handles, again)) return error.Drift;
    for (devices) |s| {
        const n = try get(bs, s.handle, &Pci.guid, &scratch);
        _ = try compare(clients(s), scratch[0..n], efi.handle);
        report.checked += 1;
    }
    if (report.checked != report.released) return error.Close;
    if (@hasDecl(@import("root"), "wake_survey")) {
        routes.step = "final block path clients";
        try media.checkPaths(bs, get, false);
    }
    routes.step = "graphics handoff";
}

// Only scalar counts and PCI identity are published. Do not call EFI at exit.
pub fn publish(padding: []u8) void {
    @memcpy(padding[0..@sizeOf(Report)], std.mem.asBytes(&report));
    routes.publish(padding[@sizeOf(Report)..]);
}

test "agent replacement and observer contamination" {
    const me: Handle = @ptrFromInt(0x3000);
    const owner: Handle = @ptrFromInt(0x4000);
    const e = Entry{ .agent_handle = owner, .controller_handle = null, .attributes = .by_driver, .open_count = 2 };
    const a = [_]Entry{e};
    var b = a;
    try std.testing.expect((try compare(&a, &b, me)).opens == 2);
    b[0].agent_handle = @ptrFromInt(0x5000);
    try std.testing.expectError(error.Drift, compare(&a, &b, me));
    try std.testing.expectError(error.UnexpectedClient, summarize(&a, owner));
    b[0].open_count = 0;
    try std.testing.expectError(error.UnexpectedClient, summarize(&b, me));
    try std.testing.expect((try summarize(&.{}, me)).entries == 0);
}
test "driver, exclusive and child relations across separate functions" {
    const agent: Handle = @ptrFromInt(0x4000);
    const child: Handle = @ptrFromInt(0x5000);
    const devs = [_]Snapshot{
        .{ .handle = @ptrFromInt(0x1000), .rid = 16, .first = 0, .count = 2 },
        .{ .handle = @ptrFromInt(0x2000), .rid = 24, .first = 2, .count = 1 },
    };
    records[0] = .{ .agent_handle = agent, .controller_handle = null, .attributes = .by_driver_exclusive, .open_count = 1 };
    records[1] = .{ .agent_handle = agent, .controller_handle = child, .attributes = .by_child_controller, .open_count = 1 };
    records[2] = records[0];
    var row: Row = .{};
    try classify(&row, devs[0], &devs);
    try std.testing.expect(row.shared == 2 and row.children == 1 and row.drivers == 1 and row.exclusive == 1);
    records[1].controller_handle = null;
    try std.testing.expectError(error.InvalidChild, classify(&row, devs[0], &devs));
}

test "relay preserves only a single pre-existing passive GOP client and counts it" {
    const me: Handle = @ptrFromInt(0x3000);
    const peer: Handle = @ptrFromInt(0x4000);
    const e = Entry{ .agent_handle = me, .controller_handle = null, .attributes = .get_protocol, .open_count = 1 };
    const a = [_]Entry{e};
    const expect = std.testing.expect;
    const reject = std.testing.expectError;
    try expect(try GopAudit.passive(&a, me));
    try expect(!try GopAudit.passive(&a, peer));
    try expect(!try GopAudit.passive(&.{}, me));
    const c = try GopAudit.checkedCounts(&a, &a, me);
    try expect(c.present == 1 and c.entries == 1 and c.opens == 1 and c.modes == 2);
    try reject(error.UnexpectedClient, compare(&a, &a, me));
    try reject(error.Drift, GopAudit.checkedCounts(&a, &.{}, me));
    try reject(error.Drift, GopAudit.checkedCounts(&.{}, &a, me));
    try reject(error.UnexpectedClient, GopAudit.passive(&.{ e, e }, me));
    var v = e;
    v.agent_handle = peer;
    try reject(error.Drift, GopAudit.checkedCounts(&a, &.{v}, me));
    try reject(error.UnexpectedClient, GopAudit.passive(&.{ v, e }, me));
    try reject(error.Drift, GopAudit.checkedCounts(&.{ v, e }, &.{ e, v }, me));
    v = e;
    v.controller_handle = peer;
    try reject(error.PassiveController, GopAudit.passive(&.{v}, me));
    try reject(error.Drift, GopAudit.checkedCounts(&a, &.{v}, me));
    v = e;
    for ([_]u32{ 0, 2 }) |n| {
        v.open_count = n;
        try reject(error.UnexpectedClient, GopAudit.passive(&.{v}, me));
        try reject(error.Drift, GopAudit.checkedCounts(&a, &.{v}, me));
    }
    v = e;
    for ([_]efi.tables.OpenProtocolAttributes{ .by_driver, .by_driver_exclusive, .exclusive, .by_child_controller, .by_handle_protocol, .test_protocol }) |attr| {
        v.attributes = attr;
        try reject(error.UnexpectedClient, GopAudit.passive(&.{v}, me));
        try reject(error.Drift, GopAudit.checkedCounts(&a, &.{v}, me));
    }
}

test "SSD refusal distinguishes self, zero opens and changed baseline without admitting them" {
    const me: Handle = @ptrFromInt(0x12345000);
    const h: Handle = @ptrFromInt(0x4000);
    boot_device = h;
    boot_read = true;
    defer {
        boot_read = false;
        boot_device = null;
        media_detail = "";
    }
    const guid = efi.protocol.SimpleFileSystem.guid;
    media.site = .{ .h = h, .id = guid, .pass = 2, .role = .matched, .index = 3 };
    const passive = Entry{ .agent_handle = me, .controller_handle = null, .attributes = .get_protocol, .open_count = 1 };
    initial_boot.count = 0;
    initial_boot.entries[0] = passive;
    try initial_boot.add(guid, 1);
    const list = [_]Entry{passive};
    try std.testing.expectError(error.UnexpectedClient, mediaCompare(&list, &list, me));
    for ([_][]const u8{ "p2 matched#3 boot=yes SimpleFS", "self=1/1 mode=2 opens=1", "ctrl=none\r\nbase=same" }) |part| try std.testing.expect(std.mem.indexOf(u8, media_detail, part) != null);
    try std.testing.expect(std.mem.indexOf(u8, media_detail, "12345000") == null);
    var zero = passive;
    zero.agent_handle = h;
    zero.controller_handle = h;
    zero.open_count = 0;
    const other = [_]Entry{ zero, passive };
    try std.testing.expectError(error.UnexpectedClient, mediaCompare(&other, &other, me));
    try std.testing.expect(std.mem.indexOf(u8, media_detail, "row=1/2 self=0/1 mode=2 opens=0") != null);
    try std.testing.expect(std.mem.indexOf(u8, media_detail, "ctrl=same\r\nbase=changed") != null);
    media_detail = "";
    try std.testing.expectError(error.Drift, mediaCompare(&list, &other, me));
    try std.testing.expectEqual(@as(usize, 0), media_detail.len);
    boot_read = false;
    try std.testing.expectError(error.UnexpectedClient, mediaCompare(&list, &list, me));
    try std.testing.expect(std.mem.indexOf(u8, media_detail, "base=n/a") != null);
}

test "three inherited path opens stay counted and cannot authorize a storage client" {
    const me: Handle = @ptrFromInt(0x1200);
    const boot: Handle = @ptrFromInt(0x2000);
    const h: Handle = @ptrFromInt(0x3000);
    boot_device = boot;
    defer boot_device = null;
    const passive = Entry{ .agent_handle = me, .controller_handle = null, .attributes = .get_protocol, .open_count = 3 };
    const other = Entry{ .agent_handle = boot, .controller_handle = h, .attributes = .by_driver, .open_count = 1 };
    var rows = [_]Entry{other} ** 10;
    rows[9] = passive;
    var s = media.Site{ .h = h, .index = 1, .role = .path, .pass = 1, .id = efi.protocol.DevicePath.guid };
    const c = try checkedMedia(s, &rows, &rows, &rows, me);
    try std.testing.expectEqual(@as(u32, 10), c.entries);
    try std.testing.expectEqual(@as(u32, 12), c.opens);
    try std.testing.expectEqual(@intFromEnum(other.attributes) | @intFromEnum(passive.attributes), c.modes);
    try std.testing.expectError(error.UnexpectedClient, compare(&rows, &rows, me));
    try std.testing.expectError(error.PathIdentity, checkedMedia(s, null, &rows, &rows, me));
    try std.testing.expectError(error.PathDrift, checkedMedia(s, rows[0..9], &rows, &rows, me));
    var changed = rows;
    changed[0].agent_handle = h;
    try std.testing.expectError(error.PathDrift, checkedMedia(s, &rows, &changed, &changed, me));
    try std.testing.expectError(error.PathDrift, checkedMedia(s, &rows, &rows, &changed, me));
    changed[0] = passive;
    try std.testing.expectError(error.UnexpectedClient, checkedMedia(s, &changed, &changed, &changed, me));
    changed[0] = other;
    changed[0].open_count = 0;
    try std.testing.expectError(error.UnexpectedClient, checkedMedia(s, &changed, &changed, &changed, me));
    changed[0].open_count = 0xffffffff;
    try std.testing.expectError(error.Overflow, checkedMedia(s, &changed, &changed, &changed, me));
    changed = rows;
    changed[9].open_count = 0;
    try std.testing.expectError(error.UnexpectedClient, checkedMedia(s, &changed, &changed, &changed, me));
    for ([_]u32{ 1, 2, 3, 4, 8, 23 }) |opens| {
        changed[9].open_count = opens;
        const result = try checkedMedia(s, &changed, &changed, &changed, me);
        try std.testing.expectEqual(9 + opens, result.opens);
        if (opens != 3) try std.testing.expectError(error.PathDrift, checkedMedia(s, &rows, &changed, &changed, me));
    }
    changed = rows;
    changed[9].controller_handle = h;
    try std.testing.expectError(error.UnexpectedClient, checkedMedia(s, &changed, &changed, &changed, me));
    changed = rows;
    changed[9].attributes = .by_driver;
    try std.testing.expectError(error.UnexpectedClient, checkedMedia(s, &changed, &changed, &changed, me));
    s.role = .controller;
    try std.testing.expectError(error.UnexpectedClient, checkedMedia(s, &rows, &rows, &rows, me));
    s.role = .matched;
    s.pass = 2;
    _ = try checkedMedia(s, &rows, &rows, &rows, me);
    s.id = efi.protocol.BlockIo.guid;
    try std.testing.expectError(error.UnexpectedClient, checkedMedia(s, &rows, &rows, &rows, me));
    s.id = efi.protocol.DevicePath.guid;
    boot_device = h;
    try std.testing.expectError(error.BootPathMissing, checkedMedia(s, &rows, &rows, &rows, me));
    boot_device = null;
    try std.testing.expectError(error.UnexpectedClient, checkedMedia(s, &rows, &rows, &rows, me));
}

test "boot path requires two ordered baselines, preserves eight opens and rejects a ninth" {
    const me: Handle = @ptrFromInt(0x1200);
    const h: Handle = @ptrFromInt(0x3000);
    boot_device = h;
    boot_read = false;
    defer {
        boot_device = null;
        boot_read = false;
        initial_boot.count = 0;
    }
    const passive = Entry{ .agent_handle = me, .controller_handle = null, .attributes = .get_protocol, .open_count = 8 };
    const other = Entry{ .agent_handle = h, .controller_handle = null, .attributes = .get_protocol, .open_count = 1 };
    var rows = [_]Entry{other} ** 9;
    rows[8] = passive;
    var s = media.Site{ .h = h, .index = 2, .role = .path, .pass = 1, .id = efi.protocol.DevicePath.guid };
    try std.testing.expectError(error.BootPathMissing, checkedMedia(s, &rows, &rows, &rows, me));
    initial_boot.count = 0;
    initial_boot.entries[0] = other;
    try initial_boot.add(efi.protocol.BlockIo.guid, 1);
    boot_read = true;
    try std.testing.expectError(error.BootPathMissing, checkedMedia(s, &rows, &rows, &rows, me));
    @memcpy(initial_boot.entries[1..10], &rows);
    try initial_boot.add(s.id, 10);
    const counts = try checkedMedia(s, &rows, &rows, &rows, me);
    try std.testing.expect(counts.entries == 9 and counts.opens == 16);
    initial_boot.entries[1].agent_handle = null;
    try std.testing.expectError(error.BootPathDrift, checkedMedia(s, &rows, &rows, &rows, me));
    initial_boot.entries[1] = other;
    var changed = rows;
    changed[8].open_count = 9;
    try std.testing.expectError(error.PathDrift, checkedMedia(s, &rows, &rows, &changed, me));
    try std.testing.expectError(error.BootPathDrift, checkedMedia(s, &changed, &changed, &changed, me));
    const detail = pathChange(s, &rows, &changed, me);
    try std.testing.expect(std.mem.indexOf(u8, detail, "self=1->1 opens=8->9 mode=2->2") != null);
    try std.testing.expect(std.mem.indexOf(u8, pathChange(s, &rows, rows[0..8], me), "rows=9->8 first=9") != null);
    s.role = .matched;
    s.pass = 2;
    _ = try checkedMedia(s, &rows, &rows, &rows, me);
    for ([_]efi.Guid{ efi.protocol.BlockIo.guid, efi.protocol.SimpleFileSystem.guid }) |g| {
        s.id = g;
        try std.testing.expectError(error.UnexpectedClient, checkedMedia(s, &rows, &rows, &rows, me));
    }
}

test "unchanged BlockIO matching this image still stops and reports the baseline" {
    const me: Handle = @ptrFromInt(0x9000);
    const h: Handle = @ptrFromInt(0x2000);
    boot_device = @ptrFromInt(0x3000);
    media.early.reset();
    media.matched.reset();
    defer {
        media.early.reset();
        media.matched.reset();
        boot_device = null;
        media_detail = "";
    }
    const g = efi.protocol.BlockIo.guid;
    media.site = .{ .role = .matched, .index = 1, .pass = 1, .h = h, .id = g };
    const a = Entry{ .agent_handle = me, .controller_handle = null, .attributes = .get_protocol, .open_count = 3 };
    const entries = [_]Entry{a};
    try media.early.add(h, g, &entries);
    try media.matched.add(h, g, &entries);
    try std.testing.expectError(error.UnexpectedClient, mediaCompare(&entries, &entries, me));
    for ([_][]const u8{ "BlockIO", "base=same", "stable=1/1", "self B1" }) |part| try std.testing.expect(std.mem.indexOf(u8, media_detail, part) != null);
    media.early.entries[0].open_count = 2;
    try std.testing.expectError(error.UnexpectedClient, mediaCompare(&entries, &entries, me));
    try std.testing.expect(std.mem.indexOf(u8, media_detail, "base=changed") != null);
    try std.testing.expect(std.mem.indexOf(u8, media_detail, "stable=0/1") != null);
}

test "distinct observer cannot reclassify an active launcher or its own BlockIO open" {
    const me: Handle = @ptrFromInt(0x1000);
    const parent: Handle = @ptrFromInt(0x2000);
    const h: Handle = @ptrFromInt(0x3000);
    var s = media.Site{ .h = h, .index = 1, .role = .matched, .pass = 1, .id = efi.protocol.BlockIo.guid };
    var e = Entry{ .agent_handle = parent, .controller_handle = null, .attributes = .get_protocol, .open_count = 3 };
    try checkLauncher(s, &.{e}, parent);
    const c = try checkedMedia(s, null, &.{e}, &.{e}, me);
    try std.testing.expect(c.entries == 1 and c.opens == 3);
    try std.testing.expectError(error.UnexpectedClient, checkedMedia(s, null, &.{e}, &.{e}, parent));
    try std.testing.expectError(error.LauncherClient, checkLauncher(s, &.{ e, e }, parent));
    try std.testing.expectError(error.NoParent, checkLauncher(s, &.{e}, null));
    e.controller_handle = h;
    try std.testing.expectError(error.LauncherClient, checkLauncher(s, &.{e}, parent));
    e.controller_handle = null;
    e.attributes = .by_driver;
    try std.testing.expectError(error.LauncherClient, checkLauncher(s, &.{e}, parent));
    e.attributes = .get_protocol;
    s.id = efi.protocol.SimpleFileSystem.guid;
    try std.testing.expectError(error.LauncherClient, checkLauncher(s, &.{e}, parent));
}
