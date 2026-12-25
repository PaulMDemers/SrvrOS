// Disposable OVMF only. Same invocation checks as the native GRUB relay.
const relay = @import("agent_relay.zig");
pub const agents = relay.agents;
pub const provider_survey = true;
pub const hold_failure = true;
pub const grub_report = true;
pub const wake_survey = true;
pub const panel_fixture = true;
pub const reportRefusal = relay.reportRefusal;

const std = @import("std");
const efi = std.os.uefi;
const Gop = efi.protocol.GraphicsOutput;
const Entry = efi.tables.ProtocolInformationEntry;
var initial: [128]Entry = undefined;
var held: [128]Entry = undefined;
var after: [128]Entry = undefined;

fn identical(a: []const Entry, b: []const Entry) !void {
    if (a.len != b.len) return error.Drift;
    for (a, b) |x, y| if (!std.meta.eql(x, y)) return error.Drift;
}

// Exercise a real firmware lookup with a tracked open already held.
// Release only the fixture's own open before the normal two-output survey.
fn exercise(bs: *efi.tables.BootServices) !void {
    const list = (try bs.locateHandleBuffer(.{ .by_protocol = &Gop.guid })) orelse return error.NoGop;
    defer bs.freePool(@ptrCast(list.ptr)) catch {};
    if (list.len == 0) return error.NoGop;
    const h = list[0];
    const n = try agents.get(bs, h, &Gop.guid, &initial);
    for (initial[0..n]) |e| if (e.agent_handle == efi.handle) return error.UnexpectedClient;
    const owned = (try bs.openProtocol(Gop, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.Gop;
    {
        defer bs.closeProtocol(h, Gop, efi.handle, null) catch reportRefusal(error.ReleaseFailed);
        const m = try agents.get(bs, h, &Gop.guid, &held);
        if (m != n + 1) return error.NoRecord;
        var matches: usize = 0;
        for (held[0..m]) |e| {
            if (e.agent_handle == efi.handle and e.controller_handle == null and e.attributes == .get_protocol and e.open_count == 1) matches += 1;
        }
        if (matches != 1) return error.NoRecord;
        if (try agents.routes.borrowGop(bs, h) != owned) return error.Gop;
        try identical(held[0..m], after[0..try agents.get(bs, h, &Gop.guid, &after)]);
    }
    try identical(initial[0..n], after[0..try agents.get(bs, h, &Gop.guid, &after)]);
}

fn survey() efi.Status {
    exercise(efi.system_table.boot_services orelse return .aborted) catch |err| reportRefusal(err);
    @import("child.zig").trace("GOP passive lookup preserved and fixture released\n");
    return @import("vector.zig").main();
}

pub fn main() efi.Status {
    return relay.dispatch(survey);
}
