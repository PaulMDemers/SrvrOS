// Disposable OVMF ESP only. Exercise a genuine tracked DevicePath open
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

fn probe(bs: *efi.tables.BootServices) !void {
    const h = agents.boot_device orelse return error.NoDevice;
    const n = try agents.get(bs, h, &DP.guid, &before);
    for (before[0..n]) |e| if (e.agent_handle == efi.handle) return error.ExistingOpen;
    _ = (try bs.openProtocol(DP, h, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.NoDevicePath;
    const result = blk: {
        defer bs.closeProtocol(h, DP, efi.handle, null) catch relay.reportRefusal(error.ReleaseFailed);
        try agents.beginMedia(bs);
        media.site = .{ .h = h, .id = DP.guid, .pass = 1, .role = .path, .index = 1 };
        var path = panel.Path{};
        break :blk panel.devicePath(bs, h, &path, agents.get, agents.mediaCompare);
    };
    if (try agents.get(bs, h, &DP.guid, &after) != n) return error.ReleaseFailed;
    for (before[0..n], after[0..n]) |a, b| if (!std.meta.eql(a, b)) return error.ReleaseFailed;
    try result;
    return error.AcceptedSelf;
}

fn survey() efi.Status {
    probe(efi.system_table.boot_services orelse return .aborted) catch |err| relay.reportRefusal(err);
    return .aborted;
}
pub fn main() efi.Status {
    return relay.dispatch(survey);
}
