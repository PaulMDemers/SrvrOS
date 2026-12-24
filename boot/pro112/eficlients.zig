// Isolated EFI image, separate ABI from the PCI and AER observers.
pub fn main() @import("std").os.uefi.Status {
    return @import("pci.zig").clients();
}
