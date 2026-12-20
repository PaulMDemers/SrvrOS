pub const mapping_trace = true;
pub fn main() @import("std").os.uefi.Status {
    return @import("observer.zig").main();
}
