// Disposable OVMF control only. Shows which menu entry ran after reset.
pub fn main() @import("std").os.uefi.Status {
    @import("child.zig").finish("default boot reached\n");
}
