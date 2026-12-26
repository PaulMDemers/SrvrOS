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

// Disposable non-boot media. Only this fixture creates tracked opens.
// OVMF coalesces repeated GETs, and CloseProtocol removes the matching
// record. Verify the complete original list before the ordinary survey.
fn exercisePath(bs: *efi.tables.BootServices) !void {
    const media = @import("storage_clients.zig");
    const panel = @import("panel.zig");
    const DP = efi.protocol.DevicePath;
    const boot = agents.boot_device orelse return error.NoDevice;
    const list = (try bs.locateHandleBuffer(.{ .by_protocol = &efi.protocol.BlockIo.guid })) orelse return error.NoBlock;
    defer bs.freePool(@ptrCast(list.ptr)) catch {};
    for (list, 0..) |h, i| {
        if (h == boot) continue;
        const n = try agents.get(bs, h, &DP.guid, &initial);
        for (initial[0..n]) |e| if (e.agent_handle == efi.handle) return error.ExistingOpen;
        const dp = (try bs.openProtocol(DP, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.NoDevicePath;
        {
            defer bs.closeProtocol(h, DP, efi.handle, null) catch reportRefusal(error.ReleaseFailed);
            for (0..2) |_| {
                if (dp != (try bs.openProtocol(DP, h, .{ .get_protocol = .{ .agent = efi.handle } }) orelse return error.NoDevicePath)) return error.PathIdentity;
            }
            const m = try agents.get(bs, h, &DP.guid, &held);
            if (m != n + 1) return error.NoRecord;
            var matches: usize = 0;
            for (held[0..m]) |e| {
                if (e.agent_handle == efi.handle and e.controller_handle == null and e.attributes == .get_protocol and e.open_count == 3) matches += 1;
            }
            if (matches != 1) return error.NoTripleOpen;
            try agents.beginMedia(bs);
            var prior = panel.Path{};
            for (1..3) |pass| {
                media.site = .{ .h = h, .index = i + 1, .role = .path, .pass = @intCast(pass), .id = DP.guid };
                var path = panel.Path{};
                try panel.devicePath(bs, h, &path, agents.get, agents.mediaCompare);
                if (pass == 2 and !std.meta.eql(path, prior)) return error.PathDrift;
                prior = path;
                const now = after[0..try agents.get(bs, h, &DP.guid, &after)];
                try identical(held[0..m], now);
                media.site.role = .matched;
                const counts = try agents.mediaCompare(now, now, efi.handle);
                if (counts.entries != m or counts.opens < 3) return error.NoRecord;
            }
            try media.checkPaths(bs, agents.get, false);
        }
        try identical(initial[0..n], after[0..try agents.get(bs, h, &DP.guid, &after)]);
        if (media.checkPaths(bs, agents.get, false)) |_| return error.AcceptedRemoval else |err| {
            if (err != error.PathDrift) return err;
        }
        return;
    }
    return error.NoNonBootPath;
}

pub fn survey() efi.Status {
    exercise(efi.system_table.boot_services orelse return .aborted) catch |err| reportRefusal(err);
    @import("child.zig").trace("GOP passive lookup preserved and fixture released\n");
    exercisePath(efi.system_table.boot_services orelse return .aborted) catch |err| reportRefusal(err);
    @import("child.zig").trace("DevicePath triple open preserved, released and removal detected\n");
    return @import("vector.zig").main();
}

pub fn main() efi.Status {
    return relay.dispatch(survey);
}
