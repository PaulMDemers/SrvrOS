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
var ids = [_]*const efi.Guid{&DP.guid};
fn open(h: Handle, id: *const efi.Guid, ptr: ?*?*anyopaque, agent: ?Handle, parent: ?Handle, attr: efi.tables.OpenProtocolAttributes) callconv(efi.cc) efi.Status {
    if (agent != null or parent != null or attr != .get_protocol) return .access_denied;
    opens += 1;
    if (id.eql(Binding.guid) and h == owner) {
        ptr.?.* = &binding;
    } else if (id.eql(DP.guid)) {
        const bytes: []const u8 = if (h == child) &child_path else if (h == output) &panel_path else if (h == controller) &root_path else return .unsupported;
        ptr.?.* = @ptrCast(@constCast(bytes.ptr));
    } else return .unsupported;
    return .success;
}
fn query(_: *Services, h: Handle, id: *const efi.Guid, dst: []Entry) !usize {
    if (!id.eql(private)) return 0;
    if (h != controller) return error.BadController;
    calls += 1;
    dst[0] = .{ .agent_handle = owner, .controller_handle = controller, .attributes = .by_driver, .open_count = if (drift and calls == 4) 2 else 1 };
    dst[1] = .{ .agent_handle = owner, .controller_handle = child, .attributes = .by_child_controller, .open_count = 1 };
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
    if (h != child) return .invalid_parameter;
    list.* = &ids;
    n.* = ids.len;
    return .success;
}
fn free(ptr: [*]align(8) u8) callconv(efi.cc) efi.Status {
    return if (@intFromPtr(ptr) == @intFromPtr(&ids)) .success else .invalid_parameter;
}
fn confirm(_: *Services, h: Handle, i: u32) !void {
    if (h != output or i != 2) return error.WrongOutput;
}
fn inspect(bs: *Services) !panel.Report {
    opens = 0;
    calls = 0;
    var step: []const u8 = "";
    return panel.capture(bs, controller, output, core, &private, Binding, query, compare, &step, .{ .output = 2, .gpu = 4, .core = 2 }, confirm);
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
    try std.testing.expect(r.passes == 2 and r.child == 1 and r.backlight == 0 and r.connector == 0 and calls == 4 and opens == 8);
    binding.image = child;
    try std.testing.expectError(error.WrongCoreImage, inspect(&bs));
    binding.image = core;
    binding.binding = controller;
    try std.testing.expectError(error.WrongCoreImage, inspect(&bs));
    binding.binding = owner;
    drift = true;
    try std.testing.expectError(error.Drift, inspect(&bs));
}
