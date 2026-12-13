const efi = @import("std").os.uefi;
const handoff = @import("main.zig");

pub fn main() efi.Status {
    return handoff.runPeerPreflight();
}
