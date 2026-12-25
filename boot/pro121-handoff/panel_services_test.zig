// Host-only service doubles exercise the same lookup path as the Mac.
// No firmware services or physical devices are used.
const std = @import("std");
const efi = std.os.uefi;
const panel = @import("panel.zig");
const Handle = efi.Handle;
const Entry = efi.tables.ProtocolInformationEntry;
const Services = efi.tables.BootServices;
const RT = efi.tables.RuntimeServices;
const DP = efi.protocol.DevicePath;
const owner: Handle = @ptrFromInt(16);
const controller: Handle = @ptrFromInt(32);
const child: Handle = @ptrFromInt(48);
const output: Handle = @ptrFromInt(64);
const core: Handle = @ptrFromInt(80);
const Binding = extern struct {
    binding: Handle,
    image: Handle,
    pub const guid align(8) = efi.protocol.LoadedImage.guid; // distinct mock GUID
};
const private align(8) = efi.tables.global_variable;
const pci = [_]u8{ 1, 1, 6, 0, 0, 2 };
const vendor = [_]u8{ 3, 10, 20, 0 } ++ [_]u8{1} ** 16;
const end = [_]u8{ 127, 255, 4, 0 };
const root_path = pci ++ end;
const child_path = pci ++ vendor ++ end;
const panel_path = pci ++ vendor ++ vendor ++ end;
var binding = Binding{ .binding = owner, .image = core };
var opens: usize = 0;
var calls: usize = 0;
var drift = false;
const secondary: Handle = @ptrFromInt(112);
const other: Handle = @ptrFromInt(128);
var secondary_binding = Binding{ .binding = secondary, .image = core };
var ids align(8) = [_]*const efi.Guid{ &DP.guid, &panel.connector_id };
var binding_ids align(8) = [_]*const efi.Guid{&Binding.guid};
var mode: enum { normal, bare, missing, unbound, late, replaced, other_image, unloaded, duplicate, exclusive, wrong_controller, stale_binding } = .normal;
var connector_calls: usize = 0;

fn imageIndex(h: Handle) !u32 {
    if (h == core) return 2;
    if (h == other) return 3;
    return error.UnloadedAgent;
}
fn open(h: Handle, id: *const efi.Guid, ptr: ?*?*anyopaque, agent: ?Handle, parent: ?Handle, attr: efi.tables.OpenProtocolAttributes) callconv(efi.cc) efi.Status {
    if (agent != null or parent != null or attr != .get_protocol) return .access_denied;
    opens += 1;
    if (id.eql(Binding.guid) and h == owner) {
        ptr.?.* = &binding;
    } else if (id.eql(Binding.guid) and h == secondary) {
        secondary_binding.image = switch (mode) {
            .other_image => other,
            .unloaded => controller,
            .replaced => if (connector_calls > 2) other else core,
            else => core,
        };
        secondary_binding.binding = if (mode == .stale_binding) owner else secondary;
        ptr.?.* = &secondary_binding;
    } else if (id.eql(DP.guid)) {
        const bytes: []const u8 = if (h == child) &child_path else if (h == output) &panel_path else if (h == controller) &root_path else return .unsupported;
        ptr.?.* = @ptrCast(@constCast(bytes.ptr));
    } else return .unsupported;
    return .success;
}
fn query(_: *Services, h: Handle, id: *const efi.Guid, dst: []Entry) !usize {
    if (id.eql(panel.connector_id)) {
        if (h != child) return error.BadController;
        connector_calls += 1;
        if (mode == .unbound) return 0;
        dst[0] = .{ .agent_handle = secondary, .controller_handle = if (mode == .wrong_controller) controller else child, .attributes = if (mode == .exclusive) .by_driver_exclusive else .by_driver, .open_count = if (mode == .late and connector_calls > 2) 2 else 1 };
        dst[1] = .{ .agent_handle = secondary, .controller_handle = output, .attributes = .by_child_controller, .open_count = 1 };
        if (mode == .duplicate) dst[1] = dst[0];
        return 2;
    }
    if (!id.eql(private)) return 0;
    if (h != controller) return error.BadController;
    calls += 1;
    dst[0] = .{ .agent_handle = owner, .controller_handle = controller, .attributes = .by_driver, .open_count = if (drift and calls == 4) 2 else 1 };
    dst[1] = .{ .agent_handle = if (mode == .bare) core else secondary, .controller_handle = child, .attributes = .by_child_controller, .open_count = 1 };
    return 2;
}
fn compare(a: []const Entry, b: []const Entry, _: Handle) !void {
    if (a.len != b.len) return error.Drift;
    for (a, b) |x, y| if (!std.meta.eql(x, y)) return error.Drift;
}
fn variable(name: [*:0]const u16, guid: *const efi.Guid, attrs: ?*RT.VariableAttributes, size: *usize, buf: ?*anyopaque) callconv(efi.cc) efi.Status {
    if (!std.mem.eql(u16, std.mem.span(name), std.unicode.utf8ToUtf16LeStringLiteral("ConOut")) or !guid.eql(efi.tables.global_variable)) return .not_found;
    if (size.* < panel_path.len) return .buffer_too_small;
    @memcpy(@as([*]u8, @ptrCast(buf.?))[0..panel_path.len], &panel_path);
    size.* = panel_path.len;
    attrs.?.* = @bitCast(@as(u32, 7));
    return .success;
}
fn protocols(h: Handle, list: *[*]*const efi.Guid, n: *usize) callconv(efi.cc) efi.Status {
    if (h == child or h == core) {
        list.* = &ids;
        n.* = if (mode == .missing or h == core) 1 else ids.len;
    } else if (h == secondary) {
        list.* = &binding_ids;
        n.* = binding_ids.len;
    } else return .invalid_parameter;
    return .success;
}
fn free(ptr: [*]align(8) u8) callconv(efi.cc) efi.Status {
    return if (@intFromPtr(ptr) == @intFromPtr(&ids) or @intFromPtr(ptr) == @intFromPtr(&binding_ids)) .success else .invalid_parameter;
}
fn confirm(_: *Services, h: Handle, i: u32) !void {
    if (h != output or i != 2) return error.WrongOutput;
}
fn inspect(bs: *Services) !panel.Report {
    opens = 0;
    calls = 0;
    connector_calls = 0;
    var step: []const u8 = "";
    return panel.capture(bs, controller, output, core, &private, Binding, query, compare, &step, .{ .output = 2, .gpu = 4, .core = 2 }, confirm, imageIndex);
}
test "read-only lookup binds the driver to its method image and detects a late client change" {
    var bs: Services = undefined;
    bs._openProtocol = open;
    bs._protocolsPerHandle = protocols;
    bs._freePool = free;
    var rt: RT = undefined;
    rt._getVariable = variable;
    var st: efi.tables.SystemTable = undefined;
    st.runtime_services = &rt;
    efi.system_table = &st;
    efi.handle = @ptrFromInt(96);
    const r = try inspect(&bs);
    try std.testing.expect(r.passes == 2 and r.child == 1 and r.backlight == 0 and r.connector == 1 and calls == 4 and connector_calls == 4 and opens == 12);
    try std.testing.expect(r.same_agent == 0 and r.link.child_binding == 1 and r.link.same_child == 1 and r.link.same_private == 0 and r.link.driver_image == r.core and r.link.child_image == r.core and r.link.output_child == 1 and r.link.output_same_agent == 1);
    mode = .bare;
    const bare = try inspect(&bs);
    try std.testing.expect(bare.link.child_binding == 0 and bare.link.same_child == 0 and bare.link.child_image == bare.core);
    mode = .other_image;
    const different = try inspect(&bs);
    try std.testing.expect(different.link.driver_image == 3 and different.link.child_image == 3 and different.link.driver_image != different.core);
    mode = .missing;
    try std.testing.expectError(error.NoConnector, inspect(&bs));
    mode = .unbound;
    try std.testing.expectError(error.NoConnectorDriver, inspect(&bs));
    mode = .late;
    try std.testing.expectError(error.ConnectorDrift, inspect(&bs));
    mode = .replaced;
    try std.testing.expectError(error.PanelDrift, inspect(&bs));
    mode = .duplicate;
    try std.testing.expectError(error.CompetingDriver, inspect(&bs));
    mode = .exclusive;
    try std.testing.expectError(error.UnexpectedMode, inspect(&bs));
    mode = .wrong_controller;
    try std.testing.expectError(error.WrongController, inspect(&bs));
    mode = .unloaded;
    try std.testing.expectError(error.UnloadedAgent, inspect(&bs));
    mode = .stale_binding;
    try std.testing.expectError(error.WrongBinding, inspect(&bs));
    mode = .normal;
    binding.image = child;
    try std.testing.expectError(error.WrongCoreImage, inspect(&bs));
    binding.image = core;
    binding.binding = controller;
    try std.testing.expectError(error.WrongCoreImage, inspect(&bs));
    binding.binding = owner;
    drift = true;
    try std.testing.expectError(error.Drift, inspect(&bs));
}
