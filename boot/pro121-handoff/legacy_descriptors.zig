// Separate terminal profile. Never follow RTADDR or IRTA. The guarded
// sampler compares both register blocks before returning their common value.
const std = @import("std");
const efi = std.os.uefi;
const Bs = efi.tables.BootServices;
const Sample = @import("prelimine.zig").Sample;
const classifier = @import("vtd_map");

pub const Bracket = struct {
    // Caller supplies static storage. The first admission (before the RAM
    // control) uses slot zero, then the immediately pre-read map replaces it.
    raw: [2][4096 * 256]u8 align(8) = undefined,
    maps: [2]classifier.Map = undefined,
    scratch: classifier.Scratch = undefined,
    count: usize = 0,

    pub fn fetch(self: *Bracket, bs: *Bs) !efi.tables.MemoryMapSlice {
        if (self.count >= 3) return error.ExtraMap;
        const slot: usize = @intFromBool(self.count == 2);
        const buf = &self.raw[slot];
        var bytes: usize = buf.len;
        var key: efi.tables.MemoryMapKey = undefined;
        var stride: usize = 0;
        var version: u32 = 0;
        // Check byte length and stride before division or typed iteration.
        if (bs._getMemoryMap(&bytes, buf, &key, &stride, &version) != .success)
            return error.MapUnavailable;
        if (version != 1 or stride < @sizeOf(efi.tables.MemoryDescriptor) or stride > 256 or
            stride % 8 != 0 or bytes == 0 or bytes > buf.len or bytes % stride != 0 or
            bytes / stride > 4096) return error.BadMap;
        self.maps[slot] = .{ .bytes = buf[0..bytes], .stride = stride, .version = version };
        self.count += 1;
        return .{ .info = .{
            .key = key,
            .descriptor_version = version,
            .descriptor_size = stride,
            .len = bytes / stride,
        }, .ptr = buf };
    }

    pub fn classify(self: *Bracket, sample: Sample) !classifier.Report {
        if (self.count != 3) return error.IncompleteBracket;
        const regs = classifier.Registers{
            .version = sample.version,
            .cap = sample.cap,
            .ecap = sample.ecap,
            .gsts = sample.gsts,
            .root = sample.root,
            .irta = sample.irta,
        };
        return classifier.compare(.{ .regs = regs, .map = self.maps[0] }, .{ .regs = regs, .map = self.maps[1] }, &self.scratch);
    }

    pub fn clear(self: *Bracket) void {
        const bytes: [*]volatile u8 = @ptrCast(self);
        @memset(bytes[0..@sizeOf(Bracket)], 0);
    }
};

pub fn describe(r: classifier.Report, release: u64, buf: *[220]u8) ![]const u8 {
    if (release == 0) return error.BadRelease;
    var stream = std.io.fixedBufferStream(buf);
    const out = stream.writer();
    try out.print("PRO STOP MAP {x:0>16} x2 IR={d}B EIME={d}\r\n", .{
        release, r.interrupt_bytes, @intFromBool(r.eime),
    });
    for ([_]classifier.Coverage{ r.root, r.interrupt }, "RI") |span, label| {
        try out.print("{c} {d}/{d} n={d} T={x:0>4}{s} A={x:0>16} D={x:0>16}\r\n", .{
            label,                            span.covered,   span.pages,                      span.segments, span.types,
            if (span.other_type) "+" else "", span.attrs_all, span.attrs_any ^ span.attrs_all,
        });
    }
    try out.writeAll("No grant. Loader stopped.");
    return stream.getWritten();
}
