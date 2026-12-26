// Q35 only. Use the reserved tail of the fixture's NVS receipt page.
// The synthetic Air "previous" fields are NOT observations of this unit.
const efi = @import("std").os.uefi;
const peer = @import("peer_root");
pub const main = @import("loader").main;

pub fn observeBeforeLoader(bs: *efi.tables.BootServices, root: u64) !u32 {
    const base = root + peer.arena_pages * 4096;
    const challenge: *const volatile u64 = @ptrFromInt(base + 144);
    const slot: *volatile [11]u64 = @ptrFromInt(base + 2048);
    const boot = challenge.*;
    if (boot == 0) return error.NoChallenge;
    for (0..11) |i| if (slot[i] != 0) return error.DirtySlot;
    const s = try @import("reader").fixtureSnapshot(bs, root);
    if (challenge.* != boot) return error.BootChanged;
    const words = [_]u64{ 0x3130545631323150, boot, 0xfed90000, 2, s.gsts, s.version, s.cap, s.ecap, s.root, s.irta };
    var check: u64 = 14695981039346656037;
    for (words, 0..) |word, i| {
        check = (check ^ word) *% 1099511628211;
        slot[i] = word;
    }
    slot[10] = check;
    for (words, 0..) |word, i| if (slot[i] != word) return error.PublishFailed;
    if (slot[10] != check) return error.PublishFailed;
    return s.gsts;
}
