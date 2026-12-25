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
    origin: Origin = .{},
    tree: Tree = .{},
    refs: References = .{},
};

// The failure record is separate from the report. Stable wire values only,
// never an error-set ordinal, handle, pointer, or partially verified row.
const Stage = enum(u32) {
    complete = 0,
    inventory = 1,
    pci_before = 2,
    open = 3,
    relations = 4,
    list_before = 5,
    clients_before = 6,
    observe = 7,
    close = 8,
    inventory_after = 9,
    pci_after = 10,
    list_after = 11,
    clients_after = 12,
    compare = 13,
    early = 14,
    origin = 15,
    tree_before = 16,
    tree_after = 17,
};
// Refusal evidence only. Bit 0 selects zero opens, bit 1 our own agent.
// These groups cannot populate the accepted client or ownership report.
const Group = extern struct {
    entries: u32 = 0,
    first: u32 = 0,
    classes: u32 = 0,
    unclassified: u32 = 0,
    modes: u32 = 0,
    anonymous: u32 = 0,
    managing: u32 = 0,
    parent: u32 = 0,
    targets: u32 = 0,
};
pub const Trace = extern struct {
    stage: Stage = .inventory,
    reason: u32 = 0,
    status: u32 = 0,
    index: u32 = 0,
    protocols: u32 = 0,
    known: u32 = 0,
    opened: u32 = 0,
    closed: u32 = 0,
    groups: [4]Group = @splat(.{}),

    fn enter(self: *Trace, stage: Stage) void {
        self.stage = stage;
        self.index = 0;
    }

    fn ok(self: *Trace, status: efi.Status) bool {
        if (status == .success) return true;
        const code = @intFromEnum(status);
        const high = @as(usize, 1) << 63;
        self.status = if (code > high and code - high < 65535) @intCast(code - high) else 65535;
        return false;
    }

    pub fn failed(self: *Trace, err: anyerror) Report {
        self.reason = switch (err) {
            error.NoPci => 1,
            error.Limit => 2,
            error.ProviderCount => 3,
            error.Information => 4,
            error.NoBuffer => 5,
            error.UnexpectedClient => 6,
            error.NoAgent => 7,
            error.Mode => 8,
            error.Drift => 9,
            error.NoChild => 10,
            error.SelfChild => 11,
            error.Duplicate => 12,
            error.Protocols => 13,
            error.NoGuid => 14,
            error.PciChild => 15,
            error.Route => 16,
            error.ChildTopology => 17,
            error.Close => 18,
            error.PciRead => 19,
            error.Link => 20,
            error.Identity => 21,
            error.Overflow => 22,
            error.ChildClients => 23,
            error.MissingNetwork => 24,
            error.EarlyDrift => 25,
            error.ImageReference => 26,
            error.BootDevice => 27,
            else => 255,
        };
        return .{};
    }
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
pub fn get(bs: *Services, h: Handle, id: *const efi.Guid, dest: []Entry, trace: *Trace) !usize {
    const read: *const fn (Handle, *const efi.Guid, *?[*]Entry, *usize) callconv(efi.cc) efi.Status =
        @ptrCast(bs._openProtocolInformation);
    var ptr: ?[*]Entry = null;
    var count: usize = 0;
    if (!trace.ok(read(h, id, &ptr, &count))) return error.Information;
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
        try validateMode(e);
        result.modes |= @intFromEnum(e.attributes);
        result.opens = try std.math.add(u32, result.opens, e.open_count);
    }
    return result;
}

fn validateMode(e: Entry) !void {
    switch (e.attributes) {
        .by_driver, .by_driver_exclusive, .exclusive, .by_child_controller => if (e.agent_handle == null) return error.NoAgent,
        .get_protocol, .by_handle_protocol, .test_protocol => {},
        else => return error.Mode,
    }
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

    fn read(self: *ChildSnapshot, bs: *Services, child: Handle, pci: efi.Guid, trace: *Trace, after: bool) !void {
        trace.enter(if (after) .list_after else .list_before);
        trace.protocols = 0;
        trace.known = 0;
        self.count = 0;
        // Check both levels of the firmware output before building a slice.
        const enumerate: *const fn (Handle, *?[*]?*const efi.Guid, *usize) callconv(efi.cc) efi.Status =
            @ptrCast(bs._protocolsPerHandle);
        var ptr: ?[*]?*const efi.Guid = null;
        var count: usize = 0;
        if (!trace.ok(enumerate(child, &ptr, &count))) return error.Protocols;
        const list = ptr orelse return error.NoBuffer;
        defer bs.freePool(@ptrCast(list)) catch {};
        if (count == 0 or count > self.ids.len) return error.Limit;
        // Copy and validate the full protocol list before asking about
        // consumers. The index is one-based within this list.
        for (list[0..count], 0..) |item, i| {
            trace.index = @intCast(i + 1);
            const id = (item orelse return error.NoGuid).*;
            if (id.eql(pci)) return error.PciChild;
            try self.add(id, 0);
            trace.protocols += 1;
            trace.known |= classMask(id);
        }
        trace.enter(if (after) .clients_after else .clients_before);
        var start: usize = 0;
        for (self.ids[0..count], 0..) |*id, i| {
            trace.index = @intCast(i + 1);
            start += try get(bs, child, id, self.entries[start..], trace);
            self.ends[i] = start;
        }
    }
};
var child_before: ChildSnapshot = .{};
var child_after: ChildSnapshot = .{};

fn classMask(id: efi.Guid) u32 {
    const p = efi.protocol;
    const classes = [_]efi.Guid{ p.DevicePath.guid, p.SimpleNetwork.guid, p.ManagedNetwork.guid, p.ManagedNetwork.ServiceBinding.guid, p.BlockIo.guid, p.SimpleFileSystem.guid, p.SimpleTextInput.guid, p.SimpleTextOutput.guid };
    for (classes, 0..) |known, bit| {
        if (id.eql(known)) return @as(u32, 1) << @intCast(bit);
    }
    return 0;
}

// Capture only open information, before even asking for Loaded Image.
// A matching agent value says nothing about who created the reference.
const Origin = extern struct {
    interfaces: u32 = 0,
    matched: u32 = 0,
    path_entries: u32 = 0,
    network_entries: u32 = 0,
    path_opens: u32 = 0,
    network_opens: u32 = 0,
};

const Early = struct {
    const Network = struct { handle: Handle, first: usize, split: usize, end: usize };
    networks: [16]Network = undefined,
    records: [512]Entry = undefined,
    count: usize = 0,

    fn read(self: *Early, bs: *Services, trace: *Trace) !void {
        self.count = 0;
        trace.enter(.early);
        const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &efi.protocol.SimpleNetwork.guid })) orelse return;
        defer bs.freePool(@ptrCast(handles.ptr)) catch {};
        if (handles.len == 0 or handles.len > self.networks.len) return error.Limit;
        var used: usize = 0;
        for (handles, 0..) |h, i| {
            trace.index = @intCast(2 * i + 1);
            for (handles[0..i]) |old| if (old == h) return error.Duplicate;
            const first = used;
            used += try get(bs, h, &efi.protocol.DevicePath.guid, self.records[used..], trace);
            const split = used;
            trace.index += 1;
            used += try get(bs, h, &efi.protocol.SimpleNetwork.guid, self.records[used..], trace);
            self.networks[i] = .{ .handle = h, .first = first, .split = split, .end = used };
        }
        self.count = handles.len;
    }

    fn origin(self: *const Early, child: Handle, image: Handle, a: *const ChildSnapshot, b: *const ChildSnapshot, trace: *Trace) !Origin {
        trace.enter(.origin);
        const net = for (self.networks[0..self.count]) |n| {
            if (n.handle == child) break n;
        } else return error.MissingNetwork;
        trace.index = 1;
        const path = try matchEarly(self.records[net.first..net.split], efi.protocol.DevicePath.guid, image, a, b);
        trace.index = 2;
        const network = try matchEarly(self.records[net.split..net.end], efi.protocol.SimpleNetwork.guid, image, a, b);
        if ((path == 0) != (network == 0)) return error.ImageReference;
        return .{
            .interfaces = @intCast(self.count),
            .matched = 1,
            .path_entries = @intCast(net.split - net.first),
            .network_entries = @intCast(net.end - net.split),
            .path_opens = path,
            .network_opens = network,
        };
    }
};

fn forProtocol(snapshot: *const ChildSnapshot, id: efi.Guid) ![]const Entry {
    var start: usize = 0;
    for (snapshot.ids[0..snapshot.count], 0..) |candidate, i| {
        if (id.eql(candidate)) return snapshot.entries[start..snapshot.ends[i]];
        start = snapshot.ends[i];
    }
    return error.MissingNetwork;
}

fn matchEarly(original: []const Entry, id: efi.Guid, image: Handle, a: *const ChildSnapshot, b: *const ChildSnapshot) !u32 {
    const before = try forProtocol(a, id);
    const after = try forProtocol(b, id);
    if (original.len != before.len or original.len != after.len) return error.EarlyDrift;
    var opens: u32 = 0;
    for (original, before, after) |e, first, last| {
        if (!std.meta.eql(e, first) or !std.meta.eql(e, last)) return error.EarlyDrift;
        if (e.agent_handle != image) continue;
        if (e.attributes != .get_protocol or e.open_count == 0 or opens != 0) return error.ImageReference;
        opens = e.open_count;
    }
    return opens;
}

var early_networks: Early = .{};

pub fn captureEntry(bs: *Services, trace: *Trace) !void {
    try early_networks.read(bs, trace);
}

fn managementTargets(e: Entry, devices: []const Snapshot, entries: []const Entry) u32 {
    var targets: u32 = 0;
    for (devices) |s| {
        for (entries[s.first..][0..s.count]) |peer| {
            if (manages(peer) and peer.agent_handle == e.agent_handle) break;
        } else continue;
        for (selected, 0..) |rid, bit| {
            if (rid == s.rid) targets |= @as(u32, 1) << @intCast(bit);
        }
    }
    return targets;
}

// Only ordinal identities cross the EFI boundary. Slots and nodes are
// one-based, with node one reserved for the linked WLAN child.
const Edge = extern struct {
    source: u8 = 0,
    slot: u8 = 0,
    class: u8 = 0,
    mode: u8 = 0,
    agent: u8 = 0,
    parent: u8 = 0,
    child: u8 = 0,
    targets: u8 = 0,
    peers: u32 = 0,
    opens: u32 = 0,
};
const Tree = extern struct {
    nodes: u32 = 0,
    agents: u32 = 0,
    edges: u32 = 0,
    protocols: u32 = 0,
    entries: u32 = 0,
    classes: u32 = 0,
    rows: [64]Edge = @splat(.{}),
};

// Classify only non-management SNP entries other than the matched image.
// IDs 1..tree.agents retain their meaning. Further identities are local to
// this snapshot. Zero means no agent. No handles leave the EFI image.
const Reference = extern struct {
    mode: u8 = 0,
    agent: u8 = 0,
    node: u8 = 0,
    controller: u8 = 0,
    parent: u8 = 0,
    targets: u8 = 0,
    peers: u8 = 0,
    path: u8 = 0,
    opens: u32 = 0,
};
const References = extern struct {
    count: u32 = 0,
    additional_agents: u32 = 0,
    rows: [16]Reference = @splat(.{}),
};

fn handleOrdinal(handles: []const Handle, h: Handle) u8 {
    for (handles, 1..) |item, i| if (item == h) return @intCast(i);
    return 0;
}

fn references(snapshot: *const ChildSnapshot, image: Handle, parent: Handle, nodes: []const Handle, agents: []const Handle, devices: []const Snapshot, entries: []const Entry) !References {
    const path = try forProtocol(snapshot, efi.protocol.DevicePath.guid);
    const network = try forProtocol(snapshot, efi.protocol.SimpleNetwork.guid);
    var result: References = .{};
    var extra: [16]Handle = undefined;
    for (network) |e| {
        if (manages(e) or e.agent_handle == image) continue;
        if (result.count == result.rows.len) return error.Limit;
        var row: Reference = .{ .mode = @intCast(@intFromEnum(e.attributes)), .opens = e.open_count };
        if (e.controller_handle) |h| {
            row.controller = handleOrdinal(nodes, h);
            if (row.controller == 0) row.controller = 255;
        }
        if (e.agent_handle) |agent| {
            row.agent = handleOrdinal(agents, agent);
            if (row.agent == 0) {
                var id = handleOrdinal(extra[0..result.additional_agents], agent);
                if (id == 0) {
                    extra[result.additional_agents] = agent;
                    result.additional_agents += 1;
                    id = @intCast(result.additional_agents);
                }
                row.agent = @intCast(agents.len + id);
            }
            row.node = handleOrdinal(nodes, agent);
            row.parent = @intFromBool(agent == parent);
            row.targets = @intCast(managementTargets(e, devices, entries));
            row.peers = managerCount(agent, devices, entries);
            for (path) |p| if (p.agent_handle == agent) {
                row.path = 1;
                break;
            };
        }
        result.rows[result.count] = row;
        result.count += 1;
    }
    return result;
}

fn managerCount(agent: Handle, devices: []const Snapshot, entries: []const Entry) u8 {
    var count: u8 = 0;
    for (devices) |s| {
        for (entries[s.first..][0..s.count]) |peer| {
            if (manages(peer) and peer.agent_handle == agent) break;
        } else continue;
        count += 1;
    }
    return count;
}

const Walk = struct {
    handles: [32]Handle = undefined,
    agents: [64]Handle = undefined,
    snapshots: [31]ChildSnapshot = undefined,
    scratch: ChildSnapshot = .{},

    fn node(self: *Walk, tree: *Tree, handle: Handle, boot: Handle, devices: []const Snapshot) !u8 {
        if (handle == boot) return error.BootDevice;
        for (devices) |s| if (s.handle == handle) return error.PciChild;
        for (self.handles[0..tree.nodes], 1..) |h, i| if (h == handle) return @intCast(i);
        if (tree.nodes == self.handles.len) return error.Limit;
        self.handles[tree.nodes] = handle;
        tree.nodes += 1;
        return @intCast(tree.nodes);
    }

    fn agentId(self: *Walk, tree: *Tree, handle: Handle) u8 {
        for (self.agents[0..tree.agents], 1..) |h, i| if (h == handle) return @intCast(i);
        // Every new agent consumes an edge, checked before this call.
        self.agents[tree.agents] = handle;
        tree.agents += 1;
        return @intCast(tree.agents);
    }

    fn append(self: *Walk, tree: *Tree, index: u8, snapshot: *const ChildSnapshot, parent: Handle, boot: Handle, devices: []const Snapshot, entries: []const Entry) !void {
        tree.protocols += @intCast(snapshot.count);
        tree.entries += @intCast(snapshot.used());
        var start: usize = 0;
        for (snapshot.ids[0..snapshot.count], 0..) |id, slot| {
            const mask = classMask(id);
            tree.classes |= mask;
            for (snapshot.entries[start..snapshot.ends[slot]]) |e| {
                try validateMode(e);
                if (!manages(e)) continue;
                if (tree.edges == tree.rows.len) return error.Limit;
                const agent = e.agent_handle.?;
                var edge: Edge = .{
                    .source = index,
                    .slot = @intCast(slot + 1),
                    .class = @intCast(mask),
                    .mode = @intCast(@intFromEnum(e.attributes)),
                    .agent = self.agentId(tree, agent),
                    .parent = @intFromBool(agent == parent),
                    .targets = @intCast(managementTargets(e, devices, entries)),
                    .opens = e.open_count,
                };
                if (e.attributes == .by_child_controller) {
                    const child = e.controller_handle orelse return error.NoChild;
                    if (child == self.handles[index - 1]) return error.SelfChild;
                    edge.child = try self.node(tree, child, boot, devices);
                }
                edge.peers = managerCount(agent, devices, entries);
                tree.rows[tree.edges] = edge;
                tree.edges += 1;
            }
            start = snapshot.ends[slot];
        }
    }

    fn capture(self: *Walk, bs: *Services, pci: efi.Guid, tree: *Tree, link: Entry, boot_device: ?Handle, devices: []const Snapshot, entries: []const Entry, trace: *Trace) !void {
        trace.enter(.tree_before);
        const boot = boot_device orelse return error.BootDevice;
        _ = try self.node(tree, link.controller_handle.?, boot, devices);
        // Process each handle once, even when multiple protocols name it.
        var i: usize = 0;
        while (i < tree.nodes) : (i += 1) {
            trace.index = @intCast(i + 1);
            const snapshot = if (i == 0) &child_before else &self.snapshots[i - 1];
            if (i != 0) {
                try readDescendant(snapshot, bs, self.handles[i], pci, trace, false);
                _ = try summarize(snapshot.entries[0..snapshot.used()], efi.handle);
            }
            try self.append(tree, @intCast(i + 1), snapshot, link.agent_handle.?, boot, devices, entries);
        }
    }

    fn verify(self: *Walk, bs: *Services, pci: efi.Guid, tree: *const Tree, trace: *Trace) !void {
        trace.enter(.tree_after);
        // childReport already checked node one. Equality of all records
        // also establishes that no new child edge was added or removed.
        for (self.handles[1..tree.nodes], 0..) |handle, i| {
            trace.index = @intCast(i + 2);
            try readDescendant(&self.scratch, bs, handle, pci, trace, true);
            try sameSnapshot(&self.snapshots[i], &self.scratch);
        }
    }
};

var walk: Walk = .{};

fn readDescendant(snapshot: *ChildSnapshot, bs: *Services, handle: Handle, pci: efi.Guid, trace: *Trace, after: bool) !void {
    var local: Trace = .{};
    snapshot.read(bs, handle, pci, &local, after) catch |err| {
        trace.status = local.status;
        return err;
    };
}

fn sameSnapshot(a: *const ChildSnapshot, b: *const ChildSnapshot) !void {
    // A suspect entry must never hide drift in a later protocol. Compare
    // all boundaries and records before deriving any diagnostic groups.
    if (a.count == 0 or a.count != b.count) return error.Drift;
    for (a.ids[0..a.count], 0..) |id, i| {
        if (!id.eql(b.ids[i]) or a.ends[i] != b.ends[i]) return error.Drift;
    }
    for (a.entries[0..a.used()], b.entries[0..b.used()]) |left, right| {
        if (!std.meta.eql(left, right)) return error.Drift;
    }
}

fn childReport(a: *const ChildSnapshot, b: *const ChildSnapshot, self: Handle, parent_agent: Handle, devices: []const Snapshot, entries: []const Entry, trace: *Trace, origin: Origin) !Child {
    try sameSnapshot(a, b);
    var groups: [4]Group = @splat(.{});
    var start: usize = 0;
    var known: u32 = 0;
    for (a.ids[0..a.count], 0..) |id, i| {
        const mask = classMask(id);
        known |= mask;
        for (a.entries[start..a.ends[i]]) |e| {
            try validateMode(e);
            const which = @as(usize, @intFromBool(e.open_count == 0)) + 2 * @as(usize, @intFromBool(e.agent_handle == self));
            const g = &groups[which];
            if (g.entries == 0) g.first = @intCast(i + 1);
            g.entries += 1;
            g.classes |= mask;
            if (mask == 0) g.unclassified += 1;
            g.modes |= @intFromEnum(e.attributes);
            if (e.agent_handle == null) g.anonymous += 1;
            if (!manages(e)) continue;
            g.managing += 1;
            if (e.agent_handle == parent_agent) g.parent += 1;
            g.targets |= managementTargets(e, devices, entries);
        }
        start = a.ends[i];
    }
    // Account for the exact two non-managing references seen on entry.
    // They remain outstanding and included in the totals. Never close them.
    const ordinary = groups[0];
    const image = groups[2];
    const pair = origin.matched == 1 and origin.path_opens != 0 and origin.network_opens != 0;
    if (groups[1].entries != 0 or groups[3].entries != 0 or
        (if (pair) image.entries != 2 or image.classes != 3 or image.modes != 2 else image.entries != 0))
    {
        trace.groups = groups;
        return error.ChildClients;
    }
    var opens: u32 = 0;
    for (a.entries[0..a.used()]) |e| opens = try std.math.add(u32, opens, e.open_count);
    return .{
        .protocols = @intCast(a.count),
        .known = known,
        .entries = @intCast(a.used()),
        .opens = opens,
        .modes = ordinary.modes | image.modes,
        .managing = ordinary.managing,
        .other = ordinary.managing - ordinary.parent,
        .targets = ordinary.targets,
    };
}

fn closeAll(bs: *Services, comptime Pci: type, trace: *Trace) void {
    for (snapshots[0..trace.opened]) |s| {
        bs.closeProtocol(s.handle, Pci, efi.handle, null) catch continue;
        trace.closed += 1;
    }
}

pub fn collect(bs: *Services, comptime Pci: type, comptime observe: anytype, record: anytype, trace: *Trace, boot_device: ?Handle) !Report {
    trace.* = .{};
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &Pci.guid })) orelse return error.NoPci;
    defer bs.freePool(@ptrCast(handles.ptr)) catch {};
    if (handles.len == 0 or handles.len > snapshots.len) return error.Limit;
    var report: Report = .{ .origin = .{ .interfaces = @intCast(early_networks.count) }, .iommu_count = try providers(bs, &iommu), .watchdog_count = try providers(bs, &watchdog) };
    trace.enter(.pci_before);
    var used: usize = 0;
    for (handles, 0..) |h, i| {
        trace.index = @intCast(i + 1);
        for (handles[0..i]) |old| if (old == h) return error.Duplicate;
        const count = try get(bs, h, &Pci.guid, records[used..], trace);
        _ = try summarize(records[used..][0..count], efi.handle);
        snapshots[i] = .{ .handle = h, .first = used, .count = count, .rid = 0 };
        used += count;
    }
    trace.enter(.open);
    var cleanup = true;
    errdefer if (cleanup) closeAll(bs, Pci, trace);
    var root: ?*Pci = null;
    var card: ?*Pci = null;
    for (handles, 0..) |h, i| {
        trace.index = @intCast(i + 1);
        const p = (try bs.openProtocol(Pci, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.NoPci;
        trace.opened += 1;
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
    trace.enter(.relations);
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
        if (boot_device == null or link.controller_handle == boot_device) return error.BootDevice;
        try child_before.read(bs, link.controller_handle.?, Pci.guid, trace, false);
        try walk.capture(bs, Pci.guid, &report.tree, link, boot_device, devices, entries, trace);
        trace.enter(.observe);
        record.data = try observe(root.?, card.?);
        record.valid = 1;
    }
    trace.enter(.close);
    cleanup = false;
    closeAll(bs, Pci, trace);
    if (trace.closed != trace.opened) return error.Close;
    trace.enter(.inventory_after);
    const again = (try bs.locateHandleBuffer(.{ .by_protocol = &Pci.guid })) orelse return error.NoPci;
    defer bs.freePool(@ptrCast(again.ptr)) catch {};
    if (!std.mem.eql(Handle, handles, again) or report.iommu_count != try providers(bs, &iommu) or
        report.watchdog_count != try providers(bs, &watchdog)) return error.Drift;
    var buf: [128]Entry = undefined;
    trace.enter(.pci_after);
    for (devices, 0..) |s, ordinal| {
        trace.index = @intCast(ordinal + 1);
        const count = try get(bs, s.handle, &Pci.guid, &buf, trace);
        const row = try compare(records[s.first..][0..s.count], buf[0..count], efi.handle);
        for (selected, 0..) |rid, i| if (s.rid == rid) {
            report.rows[i] = row;
        };
    }
    if (child) |link| {
        try child_after.read(bs, link.controller_handle.?, Pci.guid, trace, true);
        report.origin = try early_networks.origin(link.controller_handle.?, efi.handle, &child_before, &child_after, trace);
        trace.enter(.compare);
        report.child = try childReport(&child_before, &child_after, efi.handle, link.agent_handle.?, devices, entries, trace, report.origin);
        try walk.verify(bs, Pci.guid, &report.tree, trace);
        trace.enter(.compare);
        report.refs = try references(&child_before, efi.handle, link.agent_handle.?, walk.handles[0..report.tree.nodes], walk.agents[0..report.tree.agents], devices, entries);
    }
    report.checked = @intCast(handles.len);
    report.released = trace.closed;
    trace.enter(.complete);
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
    try std.testing.expectEqual(1440, @sizeOf(Report));
    try std.testing.expectEqual(1240, @offsetOf(Report, "refs"));
    try std.testing.expectEqual(192, @offsetOf(Report, "tree"));
    try std.testing.expectEqual(168, @offsetOf(Report, "origin"));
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
    var trace: Trace = .{};
    const result = try childReport(&a, &b, me, parent, &devs, &peers, &trace, .{});
    try std.testing.expectEqual(Child{ .protocols = 3, .known = 3, .entries = 3, .opens = 6, .modes = 18, .managing = 2, .other = 1, .targets = 9 }, result);
    b.entries[0].agent_handle = other;
    try std.testing.expectError(error.Drift, childReport(&a, &b, me, parent, &devs, &peers, &trace, .{}));
    b = a;
    b.ends[0] = 1;
    try std.testing.expectError(error.Drift, childReport(&a, &b, me, parent, &devs, &peers, &trace, .{}));
    b = a;
    b.ids[2] = iommu;
    try std.testing.expectError(error.Drift, childReport(&a, &b, me, parent, &devs, &peers, &trace, .{}));
}

test "child protocol query frees firmware lists and accepts an unopened interface" {
    const Fake = struct {
        const handle: Handle = @ptrFromInt(0x8000);
        var ids = [_]?*const efi.Guid{ &efi.protocol.SimpleNetwork.guid, &efi.protocol.DevicePath.guid };
        var count: usize = 2;
        var freed: usize = 0;
        var calls: usize = 0;
        var fail: bool = false;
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
            if (fail) return .not_found;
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
    var trace: Trace = .{};
    try snapshot.read(&bs, Fake.handle, iommu, &trace, false);
    try std.testing.expect(snapshot.count == 2 and snapshot.used() == 1 and Fake.calls == 2 and Fake.freed == 2);
    try std.testing.expectError(error.PciChild, snapshot.read(&bs, Fake.handle, efi.protocol.SimpleNetwork.guid, &trace, true));
    try std.testing.expect(trace.stage == .list_after and trace.index == 1);
    Fake.ids[0] = null;
    try std.testing.expectError(error.NoGuid, snapshot.read(&bs, Fake.handle, iommu, &trace, false));
    Fake.count = 65;
    try std.testing.expectError(error.Limit, snapshot.read(&bs, Fake.handle, iommu, &trace, false));
    try std.testing.expect(Fake.freed == 5 and Fake.calls == 2);
    Fake.count = 2;
    Fake.ids[0] = &efi.protocol.SimpleNetwork.guid;
    Fake.fail = true;
    const report = blk: {
        snapshot.read(&bs, Fake.handle, iommu, &trace, false) catch |err| break :blk trace.failed(err);
        return error.ExpectedFailure;
    };
    try std.testing.expectEqual(Report{}, report);
    try std.testing.expectEqual(Trace{ .stage = .clients_before, .reason = 4, .status = 14, .index = 1, .known = 3, .protocols = 2 }, trace);
    try std.testing.expect(Fake.freed == 6 and Fake.calls == 3);
}

test "PCI cleanup tries all handles and preserves a failed child query" {
    const Fake = struct {
        var attempts: usize = 0;
        fn close(h: Handle, _: *const efi.Guid, agent: Handle, controller: ?Handle) callconv(efi.cc) efi.Status {
            if (attempts >= 3 or h != snapshots[attempts].handle or agent != efi.handle or controller != null) return .invalid_parameter;
            attempts += 1;
            return if (attempts == 2) .not_found else .success;
        }
    };
    var bs: Services = undefined;
    bs._closeProtocol = Fake.close;
    efi.handle = @ptrFromInt(0x8000);
    for (snapshots[0..3], 1..) |*s, i| {
        s.* = .{ .handle = @ptrFromInt(i * 4096), .first = 0, .count = 0, .rid = 0 };
    }
    var trace: Trace = .{ .stage = .clients_before, .index = 2, .status = 14, .opened = 3 };
    closeAll(&bs, efi.protocol.SimpleNetwork, &trace);
    _ = trace.failed(error.Information);
    try std.testing.expectEqual(@as(usize, 3), Fake.attempts);
    try std.testing.expectEqual(Trace{ .stage = .clients_before, .index = 2, .status = 14, .reason = 4, .opened = 3, .closed = 2 }, trace);
}

test "complete child comparison separates zero counts, own agent and overlap without granting ownership" {
    const me: Handle = @ptrFromInt(0x1000);
    const parent: Handle = @ptrFromInt(0x2000);
    const other: Handle = @ptrFromInt(0x3000);
    const devices = [_]Snapshot{
        .{ .handle = @ptrFromInt(0x4000), .rid = 0x200, .first = 0, .count = 1 },
        .{ .handle = @ptrFromInt(0x5000), .rid = 0xa0, .first = 1, .count = 1 },
    };
    const pci = [_]Entry{
        .{ .agent_handle = parent, .controller_handle = null, .attributes = .by_driver, .open_count = 1 },
        .{ .agent_handle = other, .controller_handle = null, .attributes = .by_driver, .open_count = 1 },
    };
    var a: ChildSnapshot = .{};
    a.entries[0] = pci[0];
    a.entries[0].open_count = 0;
    a.entries[1] = pci[1];
    a.entries[2] = .{ .agent_handle = me, .controller_handle = null, .attributes = .get_protocol, .open_count = 1 };
    a.entries[3] = a.entries[2];
    a.entries[3].open_count = 0;
    try a.add(efi.protocol.SimpleNetwork.guid, 2);
    try a.add(watchdog, 4);
    var b = a;
    var trace: Trace = .{ .stage = .compare };
    b.entries[3].controller_handle = parent;
    try std.testing.expectError(error.Drift, childReport(&a, &b, me, parent, &devices, &pci, &trace, .{}));
    try std.testing.expectEqual(Trace{ .stage = .compare }, trace);
    b = a;
    try std.testing.expectError(error.ChildClients, childReport(&a, &b, me, parent, &devices, &pci, &trace, .{}));
    try std.testing.expectEqual(Report{}, trace.failed(error.ChildClients));
    try std.testing.expectEqual(@as(u32, 23), trace.reason);
    try std.testing.expectEqual(Group{ .entries = 1, .first = 1, .classes = 2, .modes = 16, .managing = 1, .targets = 8 }, trace.groups[0]);
    try std.testing.expectEqual(Group{ .entries = 1, .first = 1, .classes = 2, .modes = 16, .managing = 1, .parent = 1, .targets = 1 }, trace.groups[1]);
    try std.testing.expectEqual(Group{ .entries = 1, .first = 2, .unclassified = 1, .modes = 2 }, trace.groups[2]);
    try std.testing.expectEqual(trace.groups[2], trace.groups[3]);
}

test "pre-open network and path references stay counted only after three matching snapshots" {
    const me: Handle = @ptrFromInt(0x1000);
    const net: Handle = @ptrFromInt(0x2000);
    const driver_agent: Handle = @ptrFromInt(0x3000);
    var baseline: Early = .{};
    baseline.networks[0] = .{ .handle = net, .first = 0, .split = 1, .end = 3 };
    baseline.count = 1;
    baseline.records[0] = .{ .agent_handle = me, .controller_handle = null, .attributes = .get_protocol, .open_count = 2 };
    baseline.records[1] = .{ .agent_handle = driver_agent, .controller_handle = net, .attributes = .by_driver, .open_count = 1 };
    baseline.records[2] = .{ .agent_handle = me, .controller_handle = null, .attributes = .get_protocol, .open_count = 1 };
    var a: ChildSnapshot = .{};
    a.entries[0..2].* = baseline.records[1..3].*;
    a.entries[2] = baseline.records[0];
    try a.add(efi.protocol.SimpleNetwork.guid, 2);
    try a.add(efi.protocol.DevicePath.guid, 3);
    var b = a;
    var trace: Trace = .{};
    const origin = try baseline.origin(net, me, &a, &b, &trace);
    try std.testing.expectEqual(Origin{ .interfaces = 1, .matched = 1, .path_entries = 1, .network_entries = 2, .path_opens = 2, .network_opens = 1 }, origin);
    const row = try childReport(&a, &b, me, driver_agent, &.{}, &.{}, &trace, origin);
    try std.testing.expectEqual(Child{ .entries = 3, .protocols = 2, .known = 3, .opens = 4, .modes = 18, .managing = 1 }, row);
    try std.testing.expectError(error.MissingNetwork, baseline.origin(driver_agent, me, &a, &b, &trace));
    a.entries[2].open_count = 3;
    b = a;
    try std.testing.expectError(error.EarlyDrift, baseline.origin(net, me, &a, &b, &trace));
    a.entries[2] = baseline.records[0];
    b = a;
    b.entries[0].controller_handle = null;
    try std.testing.expectError(error.EarlyDrift, baseline.origin(net, me, &a, &b, &trace));
    b = a;
    try a.add(watchdog, 4);
    a.entries[3] = a.entries[2];
    b = a;
    try std.testing.expectError(error.ChildClients, childReport(&a, &b, me, driver_agent, &.{}, &.{}, &trace, origin));
}

test "entry matches reject duplicate, zero or managing image entries" {
    const me: Handle = @ptrFromInt(0x1000);
    const id = efi.protocol.SimpleNetwork.guid;
    var a: ChildSnapshot = .{};
    a.entries[0] = .{ .agent_handle = me, .controller_handle = null, .attributes = .by_driver, .open_count = 1 };
    try a.add(id, 1);
    try std.testing.expectError(error.ImageReference, matchEarly(a.entries[0..1], id, me, &a, &a));
    a.entries[0].attributes = .get_protocol;
    a.entries[0].open_count = 0;
    try std.testing.expectError(error.ImageReference, matchEarly(a.entries[0..1], id, me, &a, &a));
    a.entries[0].open_count = 1;
    a.entries[1] = a.entries[0];
    a.ends[0] = 2;
    try std.testing.expectError(error.ImageReference, matchEarly(a.entries[0..2], id, me, &a, &a));
}

test "management edges preserve distinct agents, repeated child links and unselected PCI sharing" {
    const root: Handle = @ptrFromInt(0x1000);
    const leaf: Handle = @ptrFromInt(0x2000);
    const boot: Handle = @ptrFromInt(0x3000);
    const parent: Handle = @ptrFromInt(0x4000);
    const agent: Handle = @ptrFromInt(0x5000);
    const devices = [_]Snapshot{
        .{ .handle = @ptrFromInt(0x6000), .rid = 0xa0, .first = 0, .count = 2 },
        .{ .handle = @ptrFromInt(0x7000), .rid = 0x555, .first = 2, .count = 1 },
    };
    const peer = Entry{ .agent_handle = agent, .controller_handle = null, .attributes = .by_driver, .open_count = 3 };
    const pci = [_]Entry{peer} ** 3;
    var tree: Tree = .{};
    _ = try walk.node(&tree, root, boot, &devices);
    var a: ChildSnapshot = .{};
    a.entries[0] = peer;
    a.entries[1] = .{ .agent_handle = agent, .controller_handle = leaf, .attributes = .by_child_controller, .open_count = 1 };
    a.entries[2] = a.entries[1];
    a.entries[3] = peer;
    a.entries[3].attributes = .get_protocol;
    try a.add(efi.protocol.SimpleNetwork.guid, 2);
    try a.add(watchdog, 4);
    try walk.append(&tree, 1, &a, parent, boot, &devices, &pci);
    try std.testing.expectEqual(@as(u32, 2), tree.nodes);
    try std.testing.expectEqual(@as(u32, 1), tree.agents);
    try std.testing.expectEqual(@as(u32, 3), tree.edges);
    try std.testing.expectEqual(Edge{ .source = 1, .slot = 1, .class = 2, .mode = 8, .agent = 1, .child = 2, .targets = 8, .peers = 2, .opens = 1 }, tree.rows[1]);
    try std.testing.expectEqual(@as(u8, 2), tree.rows[2].child);
    a.entries[0].agent_handle = parent;
    a.ends[0] = 1;
    a.count = 1;
    try walk.append(&tree, 2, &a, parent, boot, &devices, &pci);
    try std.testing.expectEqual(@as(u8, 2), tree.rows[3].agent);
    try std.testing.expectEqual(@as(u8, 1), tree.rows[3].parent);
    var b = a;
    b.entries[0].open_count += 1;
    try std.testing.expectError(error.Drift, sameSnapshot(&a, &b));
}

test "dependency traversal refuses boot, PCI and self links, missing handles and exhaustion" {
    const root: Handle = @ptrFromInt(0x1000);
    const boot: Handle = @ptrFromInt(0x2000);
    const agent: Handle = @ptrFromInt(0x3000);
    const devices = [_]Snapshot{.{ .handle = @ptrFromInt(0x4000), .rid = 0x200, .first = 0, .count = 0 }};
    var tree: Tree = .{};
    _ = try walk.node(&tree, root, boot, &devices);
    var a: ChildSnapshot = .{};
    a.entries[0] = .{ .agent_handle = agent, .controller_handle = null, .attributes = .by_child_controller, .open_count = 1 };
    try a.add(watchdog, 1);
    inline for (.{ null, root, boot, devices[0].handle }, .{ error.NoChild, error.SelfChild, error.BootDevice, error.PciChild }) |target, err| {
        a.entries[0].controller_handle = target;
        try std.testing.expectError(err, walk.append(&tree, 1, &a, agent, boot, &devices, &.{}));
    }
    for (1..32) |i| _ = try walk.node(&tree, @ptrFromInt(0x4000 + 4096 * i), boot, &devices);
    try std.testing.expectError(error.Limit, walk.node(&tree, agent, boot, &devices));
    tree.edges = tree.rows.len;
    try std.testing.expectError(error.Limit, walk.append(&tree, 1, &a, agent, boot, &devices, &.{}));
}

test "passive SNP references distinguish manager, new and absent agents" {
    const me: Handle = @ptrFromInt(0x1000);
    const driver_agent: Handle = @ptrFromInt(0x2000);
    const child: Handle = @ptrFromInt(0x3000);
    const other: Handle = @ptrFromInt(0x4000);
    const get_entry = Entry{ .agent_handle = me, .controller_handle = null, .attributes = .get_protocol, .open_count = 1 };
    const manager = Entry{ .agent_handle = driver_agent, .controller_handle = child, .attributes = .by_driver, .open_count = 1 };
    var a: ChildSnapshot = .{};
    @memset(&a.entries, get_entry);
    a.entries[1] = manager;
    a.entries[2].agent_handle = driver_agent;
    a.entries[2].open_count = 5;
    a.entries[3].agent_handle = child;
    a.entries[3].controller_handle = other;
    a.entries[3].attributes = .by_handle_protocol;
    a.entries[4].agent_handle = null;
    a.entries[4].controller_handle = child;
    a.entries[4].attributes = .test_protocol;
    a.entries[5].agent_handle = child;
    a.entries[6].agent_handle = driver_agent;
    try a.add(efi.protocol.SimpleNetwork.guid, 6);
    try a.add(efi.protocol.DevicePath.guid, 7);
    const devs = [_]Snapshot{.{ .handle = other, .rid = 0x200, .first = 0, .count = 1 }};
    const r = try references(&a, me, driver_agent, &.{child}, &.{driver_agent}, &devs, &.{manager});
    try std.testing.expectEqual(4, r.count);
    try std.testing.expectEqual(1, r.additional_agents);
    try std.testing.expectEqual(Reference{ .mode = 2, .agent = 1, .opens = 5, .parent = 1, .path = 1, .peers = 1, .targets = 1 }, r.rows[0]);
    try std.testing.expectEqual(Reference{ .mode = 1, .agent = 2, .node = 1, .controller = 255, .opens = 1 }, r.rows[1]);
    try std.testing.expectEqual(Reference{ .mode = 4, .controller = 1, .opens = 1 }, r.rows[2]);
    try std.testing.expectEqual(2, r.rows[3].agent);
    try std.testing.expectEqual(Reference{}, r.rows[4]);
    @memset(a.entries[0..17], a.entries[3]);
    a.ends[0] = 17;
    a.ends[1] = 17;
    try std.testing.expectError(error.Limit, references(&a, me, driver_agent, &.{child}, &.{driver_agent}, &devs, &.{manager}));
}
