// PCI I/O clients before Limine. Never disconnect another driver or
// request exclusive access. Keep firmware pointers out of the handoff.
const std = @import("std");
const efi = std.os.uefi;
const Services = efi.tables.BootServices;
const Entry = efi.tables.ProtocolInformationEntry;
const Handle = efi.Handle;

// EDK II MdeModulePkg/Include/Protocol/IoMmu.h and
// MdePkg/Include/Protocol/WatchdogTimer.h. Count handles, never call them.
const iommu align(8) = efi.Guid{ .time_low = 0x4e939de9, .time_mid = 0xd948, .time_high_and_version = 0x4b0f, .clock_seq_high_and_reserved = 0x88, .clock_seq_low = 0xed, .node = .{ 0xe6, 0xe1, 0xce, 0x51, 0x7c, 0x1e } };
const watchdog align(8) = efi.Guid{ .time_low = 0x665e3ff5, .time_mid = 0x46cc, .time_high_and_version = 0x11d4, .clock_seq_high_and_reserved = 0x9a, .clock_seq_low = 0x38, .node = .{ 0, 0x90, 0x27, 0x3f, 0xc1, 0x4d } };

// WLAN, RP03, SMBus, xHCI, SATA and its upstream port.
const selected = [_]u16{ 0x200, 0xe2, 0xfb, 0xa0, 0x400, 0xe4 };
const Counts = extern struct {
    present: u32 = 0,
    entries: u32 = 0,
    opens: u32 = 0,
    modes: u32 = 0,
};
const Links = extern struct {
    drivers: u32 = 0,
    children: u32 = 0,
    linked: u32 = 0,
    pci_children: u32 = 0,
    shared: u32 = 0,
    targets: u32 = 0,
};
pub const Report = extern struct {
    checked: u32 = 0,
    released: u32 = 0,
    iommu_count: u32 = 0,
    watchdog_count: u32 = 0,
    rows: [selected.len]Counts = @splat(.{}),
    links: Links = .{},
    child: Child = .{},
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

fn providers(bs: *Services, id: *const efi.Guid) !u32 {
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = id })) orelse return 0;
    defer bs.freePool(@ptrCast(handles.ptr)) catch {};
    if (handles.len == 0 or handles.len > 128) return error.ProviderCount;
    return @intCast(handles.len);
}

// An installed protocol can have zero consumers and a NULL entry buffer.
// Use the exact firmware ABI with a nullable output for this case.
fn get(bs: *Services, h: Handle, id: *const efi.Guid, dest: []Entry) !usize {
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
    var result: Counts = .{ .present = 1, .entries = @intCast(entries.len) };
    for (entries) |e| {
        if (e.agent_handle == self or e.open_count == 0) return error.UnexpectedClient;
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

fn compare(before: []const Entry, after: []const Entry, self: Handle) !Counts {
    if (before.len != after.len) return error.Drift;
    for (before, after) |a, b| if (!std.meta.eql(a, b)) return error.Drift;
    return summarize(after, self);
}

fn driver(e: Entry) bool {
    return e.attributes == .by_driver or e.attributes == .by_driver_exclusive;
}

fn manages(e: Entry) bool {
    return driver(e) or e.attributes == .by_child_controller or e.attributes == .exclusive;
}

// Compare opaque handles only within the already checked snapshot. Count
// child entries once each and shared PCI functions once regardless of opens.
fn relations(devices: []const Snapshot, entries: []const Entry) !Links {
    var result: Links = .{};
    const card = for (devices) |s| {
        if (s.rid == selected[0]) break s;
    } else return result;
    const wlan = entries[card.first..][0..card.count];
    for (wlan) |e| {
        if (driver(e)) result.drivers += 1;
        if (e.attributes != .by_child_controller) continue;
        const child = e.controller_handle orelse return error.NoChild;
        if (child == card.handle) return error.SelfChild;
        result.children += 1;
        for (wlan) |other| {
            if (driver(other) and other.agent_handle == e.agent_handle) {
                result.linked += 1;
                break;
            }
        }
        for (devices) |s| {
            if (s.handle == child) {
                result.pci_children += 1;
                break;
            }
        }
    }
    for (devices) |s| {
        if (s.rid == card.rid) continue;
        for (entries[s.first..][0..s.count]) |peer| {
            if (!manages(peer)) continue;
            for (wlan) |e| {
                if (manages(e) and peer.agent_handle == e.agent_handle) break;
            } else continue;
            result.shared += 1;
            for (selected, 0..) |rid, i| {
                if (rid == s.rid) result.targets |= @as(u32, 1) << @intCast(i);
            }
            break;
        }
    }
    return result;
}

// Inspect the one child linked to the WLAN driver. Never open a child
// interface or invoke its methods. All identities stay in the EFI image.
const Child = extern struct {
    protocols: u32 = 0,
    known: u32 = 0,
    entries: u32 = 0,
    opens: u32 = 0,
    modes: u32 = 0,
    managing: u32 = 0,
    other: u32 = 0,
    targets: u32 = 0,
};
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

    fn read(self: *ChildSnapshot, bs: *Services, child: Handle, pci: efi.Guid) !void {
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
            const id = (item orelse return error.NoGuid).*;
            if (id.eql(pci)) return error.PciChild;
            const start = self.used();
            const n = try get(bs, child, &id, self.entries[start..]);
            try self.add(id, start + n);
        }
    }
};
var child_before: ChildSnapshot = .{};
var child_after: ChildSnapshot = .{};

fn childReport(a: *const ChildSnapshot, b: *const ChildSnapshot, self: Handle, parent_agent: Handle, devices: []const Snapshot, entries: []const Entry) !Child {
    if (a.count == 0 or a.count != b.count) return error.Drift;
    const p = efi.protocol;
    const classes = [_]efi.Guid{ p.DevicePath.guid, p.SimpleNetwork.guid, p.ManagedNetwork.guid, p.ManagedNetwork.ServiceBinding.guid, p.BlockIo.guid, p.SimpleFileSystem.guid, p.SimpleTextInput.guid, p.SimpleTextOutput.guid };
    var result: Child = .{ .protocols = @intCast(a.count), .entries = @intCast(a.used()) };
    var start: usize = 0;
    for (a.ids[0..a.count], 0..) |id, i| {
        const end = a.ends[i];
        if (!id.eql(b.ids[i]) or end != b.ends[i]) return error.Drift;
        const row = try compare(a.entries[start..end], b.entries[start..end], self);
        result.opens = try std.math.add(u32, result.opens, row.opens);
        result.modes |= row.modes;
        for (classes, 0..) |known, bit| {
            if (id.eql(known)) result.known |= @as(u32, 1) << @intCast(bit);
        }
        start = end;
    }
    for (a.entries[0..a.used()]) |e| {
        if (!manages(e)) continue;
        result.managing += 1;
        if (e.agent_handle != parent_agent) result.other += 1;
        for (devices) |s| {
            for (entries[s.first..][0..s.count]) |peer| {
                if (manages(peer) and peer.agent_handle == e.agent_handle) break;
            } else continue;
            for (selected, 0..) |rid, bit| {
                if (s.rid == rid) result.targets |= @as(u32, 1) << @intCast(bit);
            }
        }
    }
    return result;
}

fn closeAll(bs: *Services, comptime Pci: type, n: usize) bool {
    var ok = true;
    for (snapshots[0..n]) |s| bs.closeProtocol(s.handle, Pci, efi.handle, null) catch {
        ok = false;
    };
    return ok;
}

pub fn collect(bs: *Services, comptime Pci: type, comptime observe: anytype, record: anytype) !Report {
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &Pci.guid })) orelse return error.NoPci;
    defer bs.freePool(@ptrCast(handles.ptr)) catch {};
    if (handles.len == 0 or handles.len > snapshots.len) return error.Limit;
    var report: Report = .{ .iommu_count = try providers(bs, &iommu), .watchdog_count = try providers(bs, &watchdog) };
    var used: usize = 0;
    for (handles, 0..) |h, i| {
        for (handles[0..i]) |old| if (old == h) return error.Duplicate;
        const count = try get(bs, h, &Pci.guid, records[used..]);
        _ = try summarize(records[used..][0..count], efi.handle);
        snapshots[i] = .{ .handle = h, .first = used, .count = count, .rid = 0 };
        used += count;
    }
    var held: usize = 0;
    errdefer _ = closeAll(bs, Pci, held);
    var root: ?*Pci = null;
    var card: ?*Pci = null;
    for (handles, 0..) |h, i| {
        const p = (try bs.openProtocol(Pci, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.NoPci;
        held += 1;
        var seg: usize = 0;
        var bus: usize = 0;
        var dev: usize = 0;
        var fun: usize = 0;
        if (p.location(p, &seg, &bus, &dev, &fun) != .success or seg != 0 or bus > 255 or dev > 31 or fun > 7) return error.Route;
        const rid: u16 = @intCast(bus << 8 | dev << 3 | fun);
        for (snapshots[0..i]) |old| if (old.rid == rid) return error.Duplicate;
        snapshots[i].rid = rid;
        if (rid == selected[0]) card = p;
        if (rid == selected[1]) root = p;
    }
    const devices = snapshots[0..handles.len];
    const entries = records[0..used];
    report.links = try relations(devices, entries);
    var child: ?Entry = null;
    // Q35 has no Mac route. Still exercise the full open/close comparison.
    if (root != null and card != null) {
        const links = report.links;
        if (links.children != 1 or links.linked != 1 or links.pci_children != 0) return error.ChildTopology;
        for (devices) |s| {
            if (s.rid != selected[0]) continue;
            for (entries[s.first..][0..s.count]) |e| {
                if (e.attributes == .by_child_controller) child = e;
            }
        }
        const link = child orelse return error.NoChild;
        try child_before.read(bs, link.controller_handle.?, Pci.guid);
        record.data = try observe(root.?, card.?);
        record.valid = 1;
    }
    const closed = closeAll(bs, Pci, held);
    held = 0;
    if (!closed) return error.Close;
    const again = (try bs.locateHandleBuffer(.{ .by_protocol = &Pci.guid })) orelse return error.NoPci;
    defer bs.freePool(@ptrCast(again.ptr)) catch {};
    if (!std.mem.eql(Handle, handles, again) or report.iommu_count != try providers(bs, &iommu) or
        report.watchdog_count != try providers(bs, &watchdog)) return error.Drift;
    var buf: [128]Entry = undefined;
    for (snapshots[0..handles.len]) |s| {
        const count = try get(bs, s.handle, &Pci.guid, &buf);
        const row = try compare(records[s.first..][0..s.count], buf[0..count], efi.handle);
        for (selected, 0..) |rid, i| if (s.rid == rid) {
            report.rows[i] = row;
        };
    }
    if (child) |link| {
        try child_after.read(bs, link.controller_handle.?, Pci.guid);
        report.child = try childReport(&child_before, &child_after, efi.handle, link.agent_handle.?, devices, entries);
    }
    report.checked = @intCast(handles.len);
    report.released = report.checked;
    return report;
}

test "driver ownership cannot be inferred from totals or a matching mode" {
    const agent: Handle = @ptrFromInt(0x1000);
    const me: Handle = @ptrFromInt(0x2000);
    const e = Entry{ .agent_handle = agent, .controller_handle = null, .attributes = .by_driver_exclusive, .open_count = 2 };
    const a = [_]Entry{e};
    const row = try compare(&a, &a, me);
    try std.testing.expect(row.modes == 48 and row.opens == 2 and row.entries == 1);
    try std.testing.expect((try compare(&.{}, &.{}, me)).present == 1);
    try std.testing.expectError(error.UnexpectedClient, compare(&a, &a, agent));
    try std.testing.expectError(error.Drift, compare(&a, &.{}, me));
    inline for (.{ "agent_handle", "controller_handle", "attributes", "open_count" }, .{ me, agent, efi.tables.OpenProtocolAttributes.by_driver, 1 }) |field, value| {
        var b = a;
        @field(b[0], field) = value;
        try std.testing.expectError(error.Drift, compare(&a, &b, me));
    }
    var b = a;
    b[0].attributes = @enumFromInt(0x40);
    try std.testing.expectError(error.Mode, summarize(&b, me));
    b[0].open_count = 0;
    try std.testing.expectError(error.UnexpectedClient, summarize(&b, me));
    b[0] = e;
    b[0].open_count = 0xffffffff;
    try std.testing.expectError(error.Overflow, summarize(&.{ b[0], e }, me));
    try std.testing.expectEqual(168, @sizeOf(Report));
}

test "child agent and peer management use handle identity, excluding incidental opens" {
    const card: Handle = @ptrFromInt(0x1000);
    const usb: Handle = @ptrFromInt(0x2000);
    const sata: Handle = @ptrFromInt(0x3000);
    const agent: Handle = @ptrFromInt(0x4000);
    const other: Handle = @ptrFromInt(0x5000);
    const devs = [_]Snapshot{
        .{ .handle = card, .rid = 0x200, .first = 0, .count = 2 },
        .{ .handle = usb, .rid = 0xa0, .first = 2, .count = 2 },
        .{ .handle = sata, .rid = 0x400, .first = 4, .count = 1 },
    };
    const d = Entry{ .agent_handle = agent, .controller_handle = card, .attributes = .by_driver_exclusive, .open_count = 3 };
    var rows = [_]Entry{ d, d, d, d, d };
    rows[1].attributes = .by_child_controller;
    rows[1].controller_handle = usb;
    rows[2].controller_handle = usb;
    rows[3].attributes = .exclusive;
    rows[4].attributes = .get_protocol;
    try std.testing.expectEqual(Links{}, try relations(devs[1..], &rows));
    try std.testing.expectEqual(Links{ .drivers = 1, .children = 1, .linked = 1, .pci_children = 1, .shared = 1, .targets = 8 }, try relations(&devs, &rows));
    rows[1].agent_handle = other;
    rows[1].controller_handle = other;
    rows[4].agent_handle = other;
    rows[4].attributes = .by_driver;
    try std.testing.expectEqual(Links{ .drivers = 1, .children = 1, .shared = 2, .targets = 24 }, try relations(&devs, &rows));
    rows[1].controller_handle = null;
    try std.testing.expectError(error.NoChild, relations(&devs, &rows));
    rows[1].controller_handle = card;
    try std.testing.expectError(error.SelfChild, relations(&devs, &rows));
}

test "child inventory preserves protocol boundaries and matches management agents only" {
    const me: Handle = @ptrFromInt(0x1000);
    const parent: Handle = @ptrFromInt(0x2000);
    const other: Handle = @ptrFromInt(0x3000);
    const devs = [_]Snapshot{
        .{ .handle = @ptrFromInt(0x4000), .rid = 0x200, .first = 0, .count = 1 },
        .{ .handle = @ptrFromInt(0x5000), .rid = 0xa0, .first = 1, .count = 1 },
        .{ .handle = @ptrFromInt(0x6000), .rid = 0x400, .first = 2, .count = 1 },
    };
    const d = Entry{ .agent_handle = parent, .controller_handle = devs[0].handle, .attributes = .by_driver, .open_count = 2 };
    var peers = [_]Entry{ d, d, d };
    peers[1].agent_handle = other;
    peers[2].agent_handle = other;
    peers[2].attributes = .get_protocol;
    var a: ChildSnapshot = .{};
    a.entries[0..3].* = peers;
    try a.add(efi.protocol.SimpleNetwork.guid, 2);
    try a.add(efi.protocol.DevicePath.guid, 3);
    try a.add(watchdog, 3);
    try std.testing.expectError(error.Duplicate, a.add(watchdog, 3));
    try std.testing.expectError(error.Limit, a.add(iommu, 260));
    var b = a;
    const result = try childReport(&a, &b, me, parent, &devs, &peers);
    try std.testing.expectEqual(Child{ .protocols = 3, .known = 3, .entries = 3, .opens = 6, .modes = 18, .managing = 2, .other = 1, .targets = 9 }, result);
    b.entries[0].agent_handle = other;
    try std.testing.expectError(error.Drift, childReport(&a, &b, me, parent, &devs, &peers));
    b = a;
    b.ends[0] = 1;
    try std.testing.expectError(error.Drift, childReport(&a, &b, me, parent, &devs, &peers));
    b = a;
    b.ids[2] = iommu;
    try std.testing.expectError(error.Drift, childReport(&a, &b, me, parent, &devs, &peers));
}

test "child protocol query frees firmware lists and accepts an unopened interface" {
    const Fake = struct {
        const handle: Handle = @ptrFromInt(0x8000);
        var ids = [_]?*const efi.Guid{ &efi.protocol.SimpleNetwork.guid, &efi.protocol.DevicePath.guid };
        var count: usize = 2;
        var freed: usize = 0;
        var calls: usize = 0;
        var rows = [_]Entry{.{ .agent_handle = @ptrFromInt(0x1000), .controller_handle = handle, .attributes = .by_driver, .open_count = 1 }};

        fn protocols(h: Handle, out: *?[*]?*const efi.Guid, len: *usize) callconv(efi.cc) efi.Status {
            if (h != handle) return .invalid_parameter;
            out.* = &ids;
            len.* = count;
            return .success;
        }
        fn information(h: Handle, id: *const efi.Guid, out: *?[*]Entry, len: *usize) callconv(efi.cc) efi.Status {
            if (h != handle) return .invalid_parameter;
            calls += 1;
            const used = id.eql(efi.protocol.SimpleNetwork.guid);
            out.* = if (used) &rows else null;
            len.* = @intFromBool(used);
            return .success;
        }
        fn release(ptr: [*]align(8) u8) callconv(efi.cc) efi.Status {
            std.debug.assert(@intFromPtr(ptr) == @intFromPtr(&ids) or @intFromPtr(ptr) == @intFromPtr(&rows));
            freed += 1;
            return .success;
        }
    };
    var bs: Services = undefined;
    bs._protocolsPerHandle = @ptrCast(&Fake.protocols);
    bs._openProtocolInformation = @ptrCast(&Fake.information);
    bs._freePool = Fake.release;
    var snapshot: ChildSnapshot = .{};
    try snapshot.read(&bs, Fake.handle, iommu);
    try std.testing.expect(snapshot.count == 2 and snapshot.used() == 1 and Fake.calls == 2 and Fake.freed == 2);
    try std.testing.expectError(error.PciChild, snapshot.read(&bs, Fake.handle, efi.protocol.SimpleNetwork.guid));
    Fake.ids[0] = null;
    try std.testing.expectError(error.NoGuid, snapshot.read(&bs, Fake.handle, iommu));
    Fake.count = 65;
    try std.testing.expectError(error.Limit, snapshot.read(&bs, Fake.handle, iommu));
    try std.testing.expect(Fake.freed == 5 and Fake.calls == 2);
}
