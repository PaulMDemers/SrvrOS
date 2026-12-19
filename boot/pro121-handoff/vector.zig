// Only for the disposable OVMF volume.
const obs = @import("observer.zig");
pub fn main() @import("std").os.uefi.Status {
    return obs.launch(@import("fixture.zig").Model) catch .aborted;
}
