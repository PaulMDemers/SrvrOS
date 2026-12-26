// EG2 observation only. Never obtain a private protocol interface, invoke
// a binding method or export a handle, device path or firmware pointer.
const std = @import("std");
const efi = std.os.uefi;
const Services = efi.tables.BootServices;
const Handle = efi.Handle;
const Entry = efi.tables.ProtocolInformationEntry;
const DP = efi.protocol.DevicePath;
const limit = 16;
const bound = 1024;
const simulated = @hasDecl(@import("root"), "panel_fixture");

// All indices are one-based in this boot only.
pub const Report = extern struct {
    synthetic: u32 = 0,
    gpu: u32 = 0,
    core: u32 = 0,
    output: u32 = 0,
    entries: u32 = 0,
    drivers: u32 = 0,
    children: u32 = 0,
    child: u32 = 0,
    same_agent: u32 = 0,
    instances: u32 = 0,
    instance: u32 = 0,
    gpu_nodes: u32 = 0,
    child_nodes: u32 = 0,
    output_nodes: u32 = 0,
    backlight: u32 = 0,
    connector: u32 = 0,
    passes: u32 = 0,
    link: Connector = .{},
};

// Image indices share the provider table. Equality flags compare actual
// agent handles, not file IDs or positions in a protocol's open list.
const Connector = extern struct {
    entries: u32 = 0,
    drivers: u32 = 0,
    children: u32 = 0,
    output_child: u32 = 0,
    output_same_agent: u32 = 0,
    child_binding: u32 = 0,
    child_image: u32 = 0,
    driver_image: u32 = 0,
    same_private: u32 = 0,
    same_child: u32 = 0,
};

pub const Path = struct {
    raw: [bound]u8 = @splat(0),
    len: usize = 0,
    nodes: u32 = 0,
    pub fn body(p: *const Path) []const u8 {
        return p.raw[0..p.len];
    }
    // Firmware DevicePath interfaces have no byte count. Advance only
    // within the fixed bound, stopping at the first complete end node.
    fn read(p: *Path, bytes: [*]const u8, size: usize) !void {
        const cap: usize = @min(bound, size);
        if (@intFromPtr(bytes) > std.math.maxInt(usize) - cap) return error.PathLimit;
        var pos: usize = 0;
        var nodes: u32 = 0;
        while (pos + 4 <= cap and nodes < 64) {
            const n = std.mem.readInt(u16, bytes[pos + 2 ..][0..2], .little);
            if (n < 4 or n > cap - pos) return error.NodeSize;
            const node = bytes[pos..][0..n];
            if (node[0] & 127 == 127) {
                if (pos == 0 or n != 4 or node[1] != 255) return error.PathEnd;
                @memcpy(p.raw[0 .. pos + 4], bytes[0 .. pos + 4]);
                p.len = pos;
                p.nodes = nodes;
                return;
            }
            if (node[0] & 128 != 0) return error.MarkedBody;
            if (node[0] == 1 and node[1] == 1 and (n != 6 or node[4] > 7 or node[5] > 31)) return error.PciNode;
            if (node[0] == 3 and node[1] == 10 and n < 20) return error.VendorNode;
            pos += n;
            nodes += 1;
        }
        return error.PathLimit;
    }
    pub fn prefix(p: *const Path, longer: *const Path) bool {
        return p.len != 0 and p.len < longer.len and std.mem.startsWith(u8, longer.body(), p.body());
    }
};

fn consoleMatch(r: *Report, raw: []const u8, target: *const Path) !void {
    var begin: usize = 0;
    var pos: usize = 0;
    var selected: u32 = 0;
    var count: u32 = 0;
    for (0..256) |_| {
        if (raw.len - pos < 4) return error.ConsoleShort;
        const node = raw[pos..];
        const n = std.mem.readInt(u16, node[2..4], .little);
        if (n < 4 or n > node.len) return error.ConsoleSize;
        if (node[0] & 127 == 127) {
            if (n != 4 or pos == begin) return error.ConsoleEnd;
            count += 1;
            if (std.mem.eql(u8, raw[begin..pos], target.body())) {
                if (selected != 0) return error.ConsoleAmbiguous;
                selected = count;
            }
            if (node[1] == 255) {
                if (pos + n != raw.len) return error.ConsoleTail;
                if (selected == 0) return error.ConsoleMismatch;
                r.instances = count;
                r.instance = selected;
                return;
            }
            if (node[1] != 1) return error.ConsoleEnd;
            begin = pos + n;
        }
        pos += n;
    }
    return error.ConsoleLimit;
}

const Sample = struct {
    report: Report = .{},
    opens: [128]Entry = undefined,
    owner: ?Handle = null,
    selected_agent: ?Handle = null,
    connector_opens: [128]Entry = undefined,
    child: [limit]?Handle = @splat(null),
    gpu: Path = .{},
    active: Path = .{},
    paths: [limit]Path = @splat(.{}),
    console: [4096]u8 = @splat(0),
    len: usize = 0,

    fn clients(s: *Sample, controller: Handle, list: []const Entry) !void {
        if (list.len > 128) return error.Limit;
        const r = &s.report;
        r.entries = @intCast(list.len);
        for (list) |entry| {
            if (entry.open_count == 0) return error.EmptyOpen;
            switch (entry.attributes) {
                .by_driver => {
                    if (s.owner != null) return error.CompetingDriver;
                    if (entry.controller_handle != null and entry.controller_handle != controller) return error.WrongController;
                    s.owner = entry.agent_handle orelse return error.NoAgent;
                    r.drivers += 1;
                },
                .by_child_controller => {
                    const child = entry.controller_handle orelse return error.NoChild;
                    if (child == controller or entry.agent_handle == null) return error.BadChild;
                    if (r.children == limit) return error.ChildLimit;
                    for (s.child[0..r.children]) |prev| if (prev == child) return error.DuplicateChild;
                    s.child[r.children] = child;
                    r.children += 1;
                },
                .by_handle_protocol, .get_protocol, .test_protocol => {},
                else => return error.UnexpectedMode,
            }
        }
        if (s.owner == null) return error.NoEg2Driver;
        if (r.children == 0) return error.NoEg2Children;
    }

    fn select(s: *Sample) !void {
        const r = &s.report;
        if (!s.gpu.prefix(&s.active)) return error.WrongGpu;
        try consoleMatch(r, s.console[0..s.len], &s.active);
        r.gpu_nodes = s.gpu.nodes;
        r.output_nodes = s.active.nodes;
        for (s.paths[0..r.children], 0..) |*p, i| {
            if (!s.gpu.prefix(p)) return error.ForeignChild;
            if (!p.prefix(&s.active)) continue;
            if (r.child != 0) return error.AmbiguousChild;
            r.child = @intCast(i + 1);
            r.child_nodes = p.nodes;
        }
        if (r.child == 0) return error.NoChildMatch;
        for (s.opens[0..r.entries]) |e| {
            if (e.attributes == .by_child_controller and e.controller_handle == s.child[r.child - 1]) {
                s.selected_agent = e.agent_handle;
                r.same_agent = @intFromBool(e.agent_handle == s.owner);
            }
        }
    }
};

// Bound all buffers in the EFI image. Never put two complete path sets
// on the firmware stack. Both are private to the observer invocation.
var first: Sample = undefined;
var last: Sample = undefined;
var before: [128]Entry = undefined;
var after: [128]Entry = undefined;

fn agree(a: *const Sample, b: *const Sample) !Report {
    if (!std.meta.eql(a.report, b.report) or a.owner != b.owner or a.len != b.len or
        !std.mem.eql(u8, a.console[0..a.len], b.console[0..b.len])) return error.PanelDrift;
    for (a.opens[0..a.report.entries], b.opens[0..b.report.entries]) |x, y| if (!std.meta.eql(x, y)) return error.ClientDrift;
    for (a.connector_opens[0..a.report.link.entries], b.connector_opens[0..b.report.link.entries]) |x, y| if (!std.meta.eql(x, y)) return error.ConnectorDrift;
    if (!std.meta.eql(a.gpu, b.gpu) or !std.meta.eql(a.active, b.active)) return error.OutputDrift;
    for (0..a.report.children) |i| if (a.child[i] != b.child[i] or !std.meta.eql(a.paths[i], b.paths[i])) return error.ChildDrift;
    var r = a.report;
    r.passes = 2;
    return r;
}

// These handles are local to the agreed sample and never enter the report.
pub fn privateAgent() usize {
    return @intFromPtr(first.owner.?);
}
pub fn connectorAgent() usize {
    for (first.connector_opens[0..first.report.link.entries]) |e| {
        if (e.attributes == .by_driver) return @intFromPtr(e.agent_handle.?);
    }
    return 0;
}

pub fn devicePath(bs: *Services, h: Handle, p: *Path, comptime get: anytype, comptime compare: anytype) !void {
    const n = try get(bs, h, &DP.guid, &before);
    _ = try compare(before[0..n], before[0..n], efi.handle);
    const dp = (try bs.openProtocol(DP, h, .{ .get_protocol = .{} })) orelse return error.NoDevicePath;
    const result = p.read(@ptrCast(dp), bound);
    const m = try get(bs, h, &DP.guid, &after);
    _ = try compare(before[0..n], after[0..m], efi.handle);
    try result;
}

pub const connector_id align(8) = efi.Guid{ .time_low = 0xcf611019, .time_mid = 0xa212, .time_high_and_version = 0x4075, .clock_seq_high_and_reserved = 0x83, .clock_seq_low = 0xa7, .node = .{ 0x39, 0xf7, 0x36, 0x4d, 0xea, 0x6b } };

fn interfaces(bs: *Services, h: Handle, r: ?*Report, comptime Binding: type) !bool {
    var binding = false;
    const enumerate: *const fn (Handle, *?[*]?*const efi.Guid, *usize) callconv(efi.cc) efi.Status = @ptrCast(bs._protocolsPerHandle);
    var ptr: ?[*]?*const efi.Guid = null;
    var n: usize = 0;
    if (enumerate(h, &ptr, &n) != .success) return error.Protocols;
    const list = ptr orelse return error.NoProtocols;
    defer bs.freePool(@ptrCast(list)) catch {};
    if (n == 0 or n > 64) return error.ProtocolLimit;
    const light = efi.Guid{ .time_low = 0xe49d0dc9, .time_mid = 0x9d03, .time_high_and_version = 0x4047, .clock_seq_high_and_reserved = 0x8c, .clock_seq_low = 0xdc, .node = .{ 0x81, 0x24, 0x58, 0xbe, 0xd4, 0x35 } };

    for (list[0..n], 0..) |item, i| {
        const id = item orelse return error.NoGuid;
        for (list[0..i]) |prev| if (prev.?.eql(id.*)) return error.DuplicateProtocol;
        if (id.eql(Binding.guid)) binding = true;
        if (r) |report| {
            if (id.eql(light)) report.backlight = 1;
            if (id.eql(connector_id)) report.connector = 1;
        }
    }
    return binding;
}

// A child record may name an image directly. Only accept that form if
// the firmware really published a loaded image on the exact handle.
// The connector's BY_DRIVER must always supply a valid Driver Binding.
fn resolve(bs: *Services, h: Handle, binding: bool, comptime Binding: type, comptime get: anytype, comptime compare: anytype, comptime imageIndex: anytype) !u32 {
    if (!binding) return imageIndex(h);
    const n = try get(bs, h, &Binding.guid, &before);
    _ = try compare(before[0..n], before[0..n], efi.handle);
    const b = (try bs.openProtocol(Binding, h, .{ .get_protocol = .{} })) orelse return error.MissingBinding;
    const matches = b.binding == h;
    const image = b.image;
    const m = try get(bs, h, &Binding.guid, &after);
    _ = try compare(before[0..n], after[0..m], efi.handle);
    if (!matches) return error.WrongBinding;
    return imageIndex(image);
}

fn connectorOwner(child: Handle, output: Handle, list: []const Entry, link: *Connector) !Handle {
    var driver: ?Handle = null;
    var output_agent: ?Handle = null;
    link.entries = @intCast(list.len);
    for (list, 0..) |e, i| {
        if (e.open_count == 0) return error.EmptyOpen;
        switch (e.attributes) {
            .by_driver => {
                if (driver != null) return error.CompetingDriver;
                if (e.controller_handle != null and e.controller_handle != child) return error.WrongController;
                driver = e.agent_handle orelse return error.NoAgent;
                link.drivers += 1;
            },
            .by_child_controller => {
                const sub = e.controller_handle orelse return error.NoChild;
                if (sub == child or e.agent_handle == null) return error.BadChild;
                for (list[0..i]) |prev| if (prev.attributes == .by_child_controller and prev.controller_handle == sub) return error.DuplicateChild;
                link.children += 1;
                if (sub == output) output_agent = e.agent_handle;
            },
            .by_handle_protocol, .get_protocol, .test_protocol => {},
            else => return error.UnexpectedMode,
        }
    }
    const owner = driver orelse return error.NoConnectorDriver;
    link.output_child = @intFromBool(output_agent != null);
    link.output_same_agent = @intFromBool(output_agent == owner);
    return owner;
}

fn traceConnector(s: *Sample, bs: *Services, output: Handle, comptime Binding: type, comptime get: anytype, comptime compare: anytype, step: *[]const u8, comptime imageIndex: anytype) !void {
    const r = &s.report;
    const child = s.child[r.child - 1].?;
    _ = try interfaces(bs, child, r, Binding);
    if (r.connector != 1) return error.NoConnector;
    step.* = "connector opens";
    const n = try get(bs, child, &connector_id, &s.connector_opens);
    const list = s.connector_opens[0..n];
    _ = try compare(list, list, efi.handle);
    const link = &r.link;
    const owner = try connectorOwner(child, output, list, link);
    const agent = s.selected_agent orelse return error.NoAgent;
    link.same_child = @intFromBool(owner == agent);
    link.same_private = @intFromBool(owner == s.owner);
    step.* = "child agent";
    const binding = try interfaces(bs, agent, null, Binding);
    link.child_binding = @intFromBool(binding);
    link.child_image = try resolve(bs, agent, binding, Binding, get, compare, imageIndex);
    step.* = "connector driver";
    link.driver_image = try resolve(bs, owner, true, Binding, get, compare, imageIndex);
    if ((link.same_child == 1 and (!binding or link.child_image != link.driver_image)) or
        (link.same_private == 1 and link.driver_image != r.core) or
        (r.same_agent == 1 and (!binding or link.child_image != r.core))) return error.BindingDrift;
    step.* = "connector recheck";
    const m = try get(bs, child, &connector_id, &after);
    _ = try compare(list, after[0..m], efi.handle);
}

fn live(s: *Sample, bs: *Services, gpu: Handle, output: Handle, core: Handle, eg2: *const efi.Guid, comptime Binding: type, comptime get: anytype, comptime compare: anytype, step: *[]const u8, comptime imageIndex: anytype) !void {
    step.* = "EG2 opens";
    const count = try get(bs, gpu, eg2, &s.opens);
    const list = s.opens[0..count];
    _ = try compare(list, list, efi.handle);
    try s.clients(gpu, list);
    const owner = s.owner.?;
    step.* = "CoreEG2 binding";
    const n = try get(bs, owner, &Binding.guid, &before);
    _ = try compare(before[0..n], before[0..n], efi.handle);
    const binding = (try bs.openProtocol(Binding, owner, .{ .get_protocol = .{} })) orelse return error.MissingBinding;
    const matches = binding.binding == owner and binding.image == core;
    const m = try get(bs, owner, &Binding.guid, &after);
    _ = try compare(before[0..n], after[0..m], efi.handle);
    if (!matches) return error.WrongCoreImage;
    step.* = "ConOut";
    const con = (try efi.system_table.runtime_services.getVariable(std.unicode.utf8ToUtf16LeStringLiteral("ConOut"), &efi.tables.global_variable, &s.console)) orelse return error.NoConsole;
    s.len = con[0].len;
    step.* = "GPU path";
    try devicePath(bs, gpu, &s.gpu, get, compare);
    step.* = "GOP path";
    try devicePath(bs, output, &s.active, get, compare);
    step.* = "EG2 child paths";
    for (0..s.report.children) |i| try devicePath(bs, s.child[i].?, &s.paths[i], get, compare);
    step.* = "active branch";
    try s.select();
    step.* = "child interfaces";
    try traceConnector(s, bs, output, Binding, get, compare, step, imageIndex);
    step.* = "EG2 recheck";
    const final = try get(bs, gpu, eg2, &after);
    _ = try compare(list, after[0..final], efi.handle);
}

const pci = [_]u8{ 1, 1, 6, 0, 0, 2 };
const vendor = [_]u8{ 3, 10, 20, 0 } ++ [_]u8{1} ** 16;
const other = [_]u8{ 3, 10, 20, 0 } ++ [_]u8{2} ** 16;
const end = [_]u8{ 127, 255, 4, 0 };
const split = [_]u8{ 127, 1, 4, 0 };
const branch = pci ++ vendor;
const active = branch ++ other;
fn path(p: *Path, bytes: []const u8) !void {
    try p.read(bytes.ptr, bytes.len);
}

// OVMF has no Apple protocol. Exercise selection with two distinct
// children, a marked end node and a multi-instance console variable.
fn fixture(s: *Sample) !void {
    const owner: Handle = @ptrFromInt(0x100);
    const controller: Handle = @ptrFromInt(0x200);
    s.opens[0] = .{ .agent_handle = owner, .controller_handle = controller, .attributes = .by_driver, .open_count = 1 };
    s.opens[1] = .{ .agent_handle = owner, .controller_handle = @ptrFromInt(0x300), .attributes = .by_child_controller, .open_count = 1 };
    s.opens[2] = .{ .agent_handle = @ptrFromInt(0x500), .controller_handle = @ptrFromInt(0x400), .attributes = .by_child_controller, .open_count = 1 };
    try s.clients(controller, s.opens[0..3]);
    try path(&s.gpu, &(pci ++ end));
    try path(&s.active, &(active ++ [_]u8{ 255, 255, 4, 0 }));
    try path(&s.paths[0], &(pci ++ other ++ end));
    try path(&s.paths[1], &(branch ++ end));
    const con = pci ++ other ++ split ++ active ++ end;
    @memcpy(s.console[0..con.len], &con);
    s.len = con.len;
    try s.select();
    s.report.backlight = 1;
    s.report.connector = 1;
    const agent = s.selected_agent.?;
    const output: Handle = @ptrFromInt(0x600);
    s.connector_opens[0] = .{ .agent_handle = agent, .controller_handle = s.child[1], .attributes = .by_driver, .open_count = 1 };
    s.connector_opens[1] = .{ .agent_handle = agent, .controller_handle = output, .attributes = .by_child_controller, .open_count = 1 };
    const link = &s.report.link;
    const driver = try connectorOwner(s.child[1].?, output, s.connector_opens[0..2], link);
    link.same_child = @intFromBool(driver == agent);
    link.same_private = @intFromBool(driver == owner);
    link.child_binding = 1;
    link.driver_image = s.report.core;
    link.child_image = s.report.core;
}

pub fn capture(bs: *Services, gpu: Handle, output: Handle, core: Handle, eg2: *const efi.Guid, comptime Binding: type, comptime get: anytype, comptime compare: anytype, step: *[]const u8, base: Report, comptime confirm: anytype, comptime imageIndex: anytype) !Report {
    const progress = @import("provider_progress.zig");
    for ([_]*Sample{ &first, &last }, 0..) |s, i| {
        if (i == 0) progress.show("05a  Private graphics survey") else progress.show("05b  Recheck graphics branch");
        @memset(std.mem.asBytes(s), 0);
        s.report = base;
        if (simulated) {
            s.report.synthetic = 1;
            try fixture(s);
        } else {
            step.* = "active GOP";
            try confirm(bs, output, base.output);
            try live(s, bs, gpu, output, core, eg2, Binding, get, compare, step, imageIndex);
        }
    }
    step.* = "branch comparison";
    return agree(&first, &last);
}

test "select an exact console instance and a unique child, reject changes even on other branches" {
    const reject = std.testing.expectError;
    first = .{};
    try fixture(&first);
    last = first;
    const r = try agree(&first, &last);
    try std.testing.expect(r.child == 2 and r.instance == 2 and r.passes == 2 and r.same_agent == 0 and r.link.same_child == 1);
    last.paths[0].raw[12] ^= 1;
    try reject(error.ChildDrift, agree(&first, &last));
    last = first;
    last.opens[0].open_count += 1;
    try reject(error.ClientDrift, agree(&first, &last));
    last = first;
    last.owner = @ptrFromInt(0x600);
    try reject(error.PanelDrift, agree(&first, &last));
    last = first;
    last.report.child = 0;
    last.paths[0] = first.paths[1];
    try reject(error.AmbiguousChild, last.select());
    last = first;
    last.report.child = 0;
    last.paths[1] = first.paths[0];
    try reject(error.NoChildMatch, last.select());
    last = first;
    last.report.child = 0;
    last.paths[0] = first.gpu;
    try reject(error.ForeignChild, last.select());
    var result: Report = .{};
    try reject(error.ConsoleAmbiguous, consoleMatch(&result, &(active ++ split ++ active ++ end), &first.active));
    try reject(error.ConsoleTail, consoleMatch(&result, &(active ++ end ++ end), &first.active));
    try reject(error.ConsoleShort, consoleMatch(&result, &(active ++ split), &first.active));
    try reject(error.ConsoleMismatch, consoleMatch(&result, &(branch ++ end), &first.active));
    try reject(error.NodeSize, path(&last.active, &.{ 1, 1, 6, 0 }));
    try reject(error.PathEnd, path(&last.active, &(active ++ split)));
    try reject(error.MarkedBody, path(&last.active, &.{ 129, 1, 6, 0, 0, 2 }));
}
test "private ownership excludes extra or exclusive drivers and duplicate children" {
    first = .{};
    try fixture(&first);
    const reject = std.testing.expectError;
    const e = first.opens[0];
    const child = first.opens[1];
    const controller = e.controller_handle.?;
    last = .{};
    try reject(error.CompetingDriver, last.clients(controller, &.{ e, e }));
    last = .{};
    try reject(error.DuplicateChild, last.clients(controller, &.{ e, child, child }));
    last = .{};
    try reject(error.NoEg2Driver, last.clients(controller, &.{child}));
    last = .{};
    try reject(error.NoEg2Children, last.clients(controller, &.{e}));
    last = .{};
    try reject(error.WrongController, last.clients(child.controller_handle.?, &.{e}));
    var exclusive = e;
    exclusive.attributes = .by_driver_exclusive;
    try reject(error.UnexpectedMode, last.clients(controller, &.{exclusive}));
}
