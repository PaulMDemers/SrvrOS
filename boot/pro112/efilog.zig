// Separate build only. Preserve the original EFI observer ABI for older trials.
pub fn main() @import("std").os.uefi.Status {
    return @import("pci.zig").paired();
}
