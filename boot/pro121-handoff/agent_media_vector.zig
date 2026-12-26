// Disposable OVMF ESP only. Reproduce eight tracked DevicePath opens
// on the boot volume, restoring the original list before returning to GRUB.
const std = @import("std");
const efi = std.os.uefi;
const DP = efi.protocol.DevicePath;
const Entry = efi.tables.ProtocolInformationEntry;
const relay = @import("agent_relay.zig");
const panel = @import("panel.zig");
const media = @import("storage_clients.zig");
pub const agents = relay.agents;
pub const wake_survey = true;
pub const provider_survey = true;
pub const hold_failure = true;
pub const grub_report = true;

var before: [128]Entry = undefined;
var after: [128]Entry = undefined;

fn hold(bs: *efi.tables.BootServices, h: efi.Handle) !void {
    _ = (try bs.openProtocol(DP, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.NoDevicePath;
}

fn exercise(bs: *efi.tables.BootServices, h: efi.Handle, n: usize) !void {
    try hold(bs, h);
    defer bs.closeProtocol(h, DP, efi.handle, null) catch relay.reportRefusal(error.ReleaseFailed);
    for (1..8) |_| try hold(bs, h);
    try agents.beginMedia(bs);
    const list = (try bs.locateHandleBuffer(.{ .by_protocol = &efi.protocol.BlockIo.guid })) orelse return error.NoBlock;
    defer bs.freePool(@ptrCast(list.ptr)) catch {};
    const i = std.mem.indexOfScalar(efi.Handle, list, h) orelse return error.NoBootHandle;
    media.site = .{ .h = h, .id = DP.guid, .pass = 1, .role = .path, .index = i + 1 };
    const saved = try media.initialPath(media.site);
    if (saved.len != n + 1) return error.NoRecord;
    var matches: usize = 0;
    for (saved) |e| {
        if (e.agent_handle == efi.handle and e.attributes == .get_protocol and e.controller_handle == null and e.open_count == 8) matches += 1;
    }
    if (matches != 1) return error.NoEightOpen;
    var original = panel.Path{};
    try panel.devicePath(bs, h, &original, agents.get, agents.mediaCompare);
    media.site.pass = 2;
    var repeated = panel.Path{};
    try panel.devicePath(bs, h, &repeated, agents.get, agents.mediaCompare);
    if (!std.meta.eql(original, repeated)) return error.DifferentPath;
    try media.checkPaths(bs, agents.get, false);
    // Only the disposable image adds a ninth open. It must be refused
    // before a fresh lookup, even when no agent or attribute changed.
    try hold(bs, h);
    var rejected = panel.Path{};
    try panel.devicePath(bs, h, &rejected, agents.get, agents.mediaCompare);
    return error.AcceptedDrift;
}

fn probe(bs: *efi.tables.BootServices) !void {
    const h = agents.boot_device orelse return error.NoDevice;
    const n = try agents.get(bs, h, &DP.guid, &before);
    for (before[0..n]) |e| if (e.agent_handle == efi.handle) return error.ExistingOpen;
    const result = exercise(bs, h, n);
    if (try agents.get(bs, h, &DP.guid, &after) != n) return error.ReleaseFailed;
    for (before[0..n], after[0..n]) |a, b| if (!std.meta.eql(a, b)) return error.ReleaseFailed;
    try result;
    return error.AcceptedDrift;
}

fn survey() efi.Status {
    probe(efi.system_table.boot_services orelse return .aborted) catch |err| relay.reportRefusal(err);
    return .aborted;
}
pub fn main() efi.Status {
    return relay.dispatch(survey);
}
