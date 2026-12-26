// Disposable GRUB fixture only. No protocol is opened on the synthetic
// handles. They exist only as identities in local metadata arrays.
const efi = @import("std").os.uefi;
const relay = @import("agent_relay.zig");
const media = @import("storage_clients.zig");
const Entry = efi.tables.ProtocolInformationEntry;
pub const agents = relay.agents;
pub const wake_survey = true;
pub const provider_survey = true;
pub const hold_failure = true;
pub const grub_report = true;

fn probe() !void {
    const h: efi.Handle = @ptrFromInt(0x2000);
    const b = agents.boot_device orelse return error.NoBoot;
    if (h == b or h == efi.handle or b == efi.handle) return error.BadFixture;
    const g = efi.protocol.BlockIo.guid;
    const self = Entry{ .agent_handle = efi.handle, .controller_handle = null, .attributes = .get_protocol, .open_count = 3 };
    const peer = Entry{ .agent_handle = h, .controller_handle = b, .attributes = .by_driver, .open_count = 1 };
    var list = [_]Entry{peer} ** 9;
    list[8] = self;
    for ([_]@TypeOf(&media.early){ &media.early, &media.matched }) |c| {
        c.reset();
        try c.add(h, g, &list);
        try c.add(b, g, &.{peer});
        try c.add(b, efi.protocol.SimpleFileSystem.guid, &.{self});
    }
    media.site = .{ .role = .matched, .index = 1, .pass = 1, .h = h, .id = g };
    _ = try agents.mediaCompare(&list, &list, efi.handle);
    return error.AcceptedBlock;
}
fn survey() efi.Status {
    probe() catch |err| relay.reportRefusal(err);
    return .aborted;
}
pub fn main() efi.Status {
    return relay.dispatch(survey);
}
