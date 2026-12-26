// Private part of the existing Pro observation page. Neither register
// pointer is followed, exported in the clear or used for memory access.
const std = @import("std");
const sampler = @import("prelimine.zig");
const Hash = std.crypto.hash.sha2.Sha256;
pub const Wire = extern struct {
    tag: u64 = 0x3132315654440001,
    release: u64,
    nonce: u64,
    page: u64,
    synthetic: u64,
    measured: u64,
    unit: u64 = sampler.unit,
    status: u64,
    pointers: [32]u8,
    check: [32]u8,
};
comptime {
    if (@sizeOf(Wire) != 128 or @offsetOf(Wire, "check") != 96) @compileError("VT-d receipt layout");
}

pub fn encode(s: sampler.Sample, release: u64, nonce: u64, page: u64, synthetic: bool, measured: u64) !Wire {
    if (s.version != 0x10 or s.cap != 0x00d2008c20660462 or s.ecap != 0xf010da or
        s.gsts != 0xc3000000 or s.root & ~@as(u64, 4095) == 0 or s.irta & ~@as(u64, 4095) == 0)
        return error.UnqualifiedRemapper;
    if (release == 0 or nonce == 0 or measured <= nonce or page == 0 or page & 4095 != 0)
        return error.BadBinding;
    var wire = Wire{ .release = release, .nonce = nonce, .page = page, .synthetic = @intFromBool(synthetic), .measured = measured, .status = s.gsts, .pointers = undefined, .check = undefined };
    const words = [_]u64{ release, nonce, s.root, s.irta };
    Hash.hash(std.mem.asBytes(&words), &wire.pointers, .{});
    Hash.hash(std.mem.asBytes(&wire)[0..96], &wire.check, .{});
    return wire;
}
