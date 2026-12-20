// Host and OVMF only. No native adapter imports this file.
const obs = @import("observer.zig");
const efi = @import("std").os.uefi;
pub const Model = struct {
    pub var device: Model = .{};
    pub var smi: u32 = 5;
    pub fn cpu() ?obs.CpuSample {
        return .{ .id = 0, .count = smi };
    }
    pub fn find(_: *efi.tables.BootServices) !*Model {
        return &device;
    }
    fail: enum { none, foreign, plane, fence, missing, ring, alias, ram, guard, drift, read } = .none,
    passes: usize = 0,
    flag_page: ?usize = null,
    pub fn cfg(self: *Model, off: u32) !u32 {
        return switch (off) {
            0 => if (self.fail == .foreign) @as(u32, 0x16268086) else 0x162b8086,
            4 => 7,
            8 => 0x03000009,
            0x2c => 0x013f106b,
            0x10 => 0xc0000004,
            0x18 => 0xb000000c,
            0x14, 0x1c => 0,
            0x50 => 0x2c1,
            0x5c => 0x90000000,
            else => error.UnexpectedConfig,
        };
    }
    pub fn word(self: *Model, off: u64) !u32 {
        if (off >= 0x100008 and off < 0x100100) return 0;
        return switch (off) {
            0x6001c => 0x09ff063f,
            0x70180 => 0x98000400,
            0x70188 => 10240,
            0x7019c, 0x701a4, 0x71180, 0x72180 => 0,
            0x701ac => if (self.fail == .plane) @as(u32, 4096) else 0,
            0x100000 => 1,
            0x100004 => if (self.fail == .fence) @as(u32, 0) else 0x021ff04f,
            else => error.UnexpectedRegister,
        };
    }
    pub fn ggttChunk(self: *Model, off: u64, words: *[1024]u32) !void {
        if (!@import("builtin").is_test and off == 0x800000) @import("child.zig").trace("survey\n");
        if (off == 0x800000) self.passes += 1;
        if (self.fail == .read) return error.Read;
        for (0..512) |i| {
            const page = (off - 0x800000) / 8 + i;
            var low: u32 = if (page >= 16383) 0x90001001 else @intCast(0x90001001 + 4096 * page);
            if (self.fail == .missing and page == 4127) low = 0;
            if (self.fail == .ring and page == 16111) low = 0x90001001;
            if (self.fail == .alias and page == 5000) low = 0x92201001;
            if (self.fail == .ram and page == 8192) low = 0x200001;
            if (self.fail == .guard and page == 1048575) low = 0;
            if (self.fail == .drift and page == 12863 and self.passes == 2) low ^= 2;
            if (@import("builtin").is_test and self.flag_page == page) low ^= 2;
            words[i * 2] = low;
            words[i * 2 + 1] = 0;
        }
    }
};
