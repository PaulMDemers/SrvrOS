// Disposable OVMF only. Report refusal reasons on the VM debug port.
pub const mapping_trace = true;
pub fn main() @import("std").os.uefi.Status {
    return @import("observer.zig").launch(@import("fixture.zig").Model) catch |err| {
        @import("child.zig").trace(@errorName(err));
        return .aborted;
    };
}
