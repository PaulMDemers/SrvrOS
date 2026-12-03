const std = @import("std");

pub const region_begin = 0x8afa7000;
pub const region_end = 0x8afdf000;
pub const max_pages = 128;
const page_bytes = 4096;
const address_bits: u64 = 0x000ffffffffff000;
const physical_limit = 1 << 39;
pub const Page = [512]u64;
const State = enum(u32) { unavailable = 1, complete, outside, format, budget, changed };

pub const Summary = extern struct {
    magic: [4]u8 = "PVA2".*,
    state: State = .unavailable,
    pages: u32 = 0,
    contexts: u32 = 0,
    translated: u32 = 0,
    passthrough: u32 = 0,
    device_tlb: u32 = 0,
    targets: u32 = 0,
    digest: u64 = 14695981039346656037,
    root: u64 = 0,
    stopped_page: u64 = 0,
    first_writer: u32 = 0,
    first_passthrough: u32 = 0,
};

comptime {
    if (@sizeOf(Summary) != 64) @compileError("Unexpected EFI peer audit layout");
}

pub fn scan(reader: anytype, root: u64, agaw: u5, copies: *[max_pages]Page) Summary {
    var walker: Walker(@TypeOf(reader)) = .{
        .reader = reader, .agaw = agaw, .copies = copies, .summary = .{ .root = root },
    };
    walker.readRoot(root) catch |err| {
        walker.summary.state = switch (err) {
            error.Outside => .outside,
            error.Format => .format,
            error.Budget => .budget,
        };
        return walker.summary;
    };
    for (walker.sources[0..walker.summary.pages], copies[0..walker.summary.pages]) |address, *copy| {
        const words = reader.page(address) orelse {
            walker.summary.state = .outside;
            walker.summary.stopped_page = address;
            return walker.summary;
        };
        for (copy, 0..) |word, index| {
            if (word == words[index]) continue;
            walker.summary.state = .changed;
            walker.summary.stopped_page = address;
            return walker.summary;
        }
    }
    walker.summary.state = .complete;
    return walker.summary;
}

fn Walker(comptime Reader: type) type {
    return struct {
        const Self = @This();
        const Error = error{ Outside, Format, Budget };
        const Slot = struct { role: u8, walked: bool = false, writable: bool = false };

        reader: Reader,
        agaw: u5,
        copies: *[max_pages]Page,
        summary: Summary,
        sources: [max_pages]u64 = undefined,
        slots: [max_pages]Slot = undefined,

        fn mix(self: *Self, word: u64) void {
            self.summary.digest = (self.summary.digest ^ word) *% 1099511628211;
        }

        fn page(self: *Self, address: u64, role: u8) Error!usize {
            self.summary.stopped_page = address;
            if (address < page_bytes or address >= physical_limit or address % page_bytes != 0)
                return error.Outside;
            const index: usize = self.summary.pages;
            if (std.mem.indexOfScalar(u64, self.sources[0..index], address)) |existing| {
                if (self.slots[existing].role != role) return error.Format;
                return existing;
            }
            if (index == max_pages) return error.Budget;
            const words = self.reader.page(address) orelse return error.Outside;
            self.sources[index] = address;
            const copy = &self.copies[index];
            self.mix(address);
            for (copy, 0..) |*word, i| {
                word.* = words[i];
                self.mix(word.*);
            }
            self.slots[index] = .{ .role = role };
            self.summary.pages += 1;
            return index;
        }

        fn readRoot(self: *Self, address: u64) Error!void {
            const words = &self.copies[try self.page(address, 5)];
            for (0..256) |bus| {
                const low = words[bus * 2];
                if (low & 1 == 0) continue;
                self.summary.stopped_page = address;
                if (low & ~(address_bits | 1) != 0 or words[bus * 2 + 1] != 0)
                    return error.Format;
                try self.readContext(low & address_bits, @intCast(bus));
            }
            self.summary.stopped_page = 0;
        }

        fn readContext(self: *Self, address: u64, bus: u8) Error!void {
            const words = &self.copies[try self.page(address, 6)];
            for (0..256) |devfn| {
                const low = words[devfn * 2];
                if (low & 1 == 0) continue;
                const high = words[devfn * 2 + 1];
                const aw = high & 7;
                const kind = (low >> 2) & 3;
                self.summary.stopped_page = address;
                if (low & ~(address_bits | 15) != 0 or high & ~@as(u64, 0x00ffff07) != 0 or
                    aw < 1 or aw > 2 or kind == 3) return error.Format;
                if (self.agaw & (@as(u5, 1) << @as(u3, @intCast(aw))) == 0) return error.Format;
                const requester = (@as(u32, bus) << 8) + @as(u32, @intCast(devfn)) + 1;
                self.summary.contexts += 1;
                if (kind == 2) {
                    self.summary.passthrough += 1;
                    if (self.summary.first_passthrough == 0) self.summary.first_passthrough = requester;
                    continue;
                }
                self.summary.translated += 1;
                self.summary.device_tlb += @intFromBool(kind == 1);
                try self.readTranslation(low & address_bits, @intCast(aw + 2), true, requester);
            }
        }

        fn readTranslation(self: *Self, address: u64, level: u8, writable: bool, requester: u32) Error!void {
            const index = try self.page(address, level);
            const slot = &self.slots[index];
            if (slot.walked and (slot.writable or !writable)) return;
            const words = &self.copies[index];
            slot.walked = true;
            slot.writable = writable;
            for (0..words.len) |i| {
                const word = words[i];
                if (word & 3 == 0) continue;
                const physical = word & address_bits;
                const large = level > 1 and word & (1 << 7) != 0;
                const writes = writable and word & 2 != 0;
                self.summary.stopped_page = address;
                if (physical >= physical_limit or (large and level != 2 and level != 3))
                    return error.Format;
                if (level == 1 or large) {
                    const bytes = @as(u64, 1) << @intCast(12 + 9 * (level - 1));
                    if (physical % bytes != 0) return error.Format;
                    if (writes) self.noteTarget(physical, physical + bytes, requester);
                } else {
                    try self.readTranslation(physical, level - 1, writes, requester);
                }
            }
        }

        fn noteTarget(self: *Self, start: u64, end: u64, requester: u32) void {
            // GMADR, GTTMMADR and the complete reserved graphics backing interval.
            const hit = @as(u32, @intFromBool(start < 0xc0000000 and 0xb0000000 < end)) |
                (@as(u32, @intFromBool(start < 0xc1000000 and 0xc0000000 < end)) << 1) |
                (@as(u32, @intFromBool(start < 0x90000000 and 0x8b800000 < end)) << 2);
            self.summary.targets |= hit;
            if (hit != 0 and self.summary.first_writer == 0) self.summary.first_writer = requester;
        }
    };
}

test "legacy tables honor the complete write path and identify passthrough" {
    const context = 0x7877f000;
    const translation = 0x773a6000;
    const Fixture = struct {
        pages: [5]Page = @splat(@splat(0)),
        change_context_on_recheck: bool = false,
        context_reads: u8 = 0,

        pub fn page(self: *@This(), address: u64) ?*const volatile Page {
            if (address == context) {
                self.context_reads += 1;
                if (self.change_context_on_recheck and self.context_reads == 2) self.pages[1][50] = 1;
                return &self.pages[1];
            }
            if (address == translation) return &self.pages[4];
            if (address < region_begin) return null;
            const index = (address - region_begin) / page_bytes;
            return if (index < self.pages.len) &self.pages[index] else null;
        }
    };
    var f: Fixture = .{};
    var copies: [max_pages]Page = undefined;
    f.pages[0][0] = context | 1;
    f.pages[1][2 * 0xa0] = (region_begin + 2 * page_bytes) | 1;
    f.pages[1][2 * 0xa0 + 1] = 1;
    f.pages[1][2 * 0xfa] = 9;
    f.pages[1][2 * 0xfa + 1] = 1;
    f.pages[2][0] = (region_begin + 3 * page_bytes) | 3;
    f.pages[3][0] = 0xb0000083;
    f.pages[3][1] = translation | 1;
    f.pages[4][0] = 0x8c001003;
    const read_only = scan(&f, region_begin, 1 << 1, &copies);
    try std.testing.expectEqual(State.complete, read_only.state);
    try std.testing.expectEqual(@as(u32, 5), read_only.pages);
    try std.testing.expectEqual(@as(u32, 2), read_only.contexts);
    try std.testing.expectEqual(@as(u32, 1), read_only.translated);
    try std.testing.expectEqual(@as(u32, 1), read_only.passthrough);
    try std.testing.expectEqual(@as(u32, 0xa1), read_only.first_writer);
    try std.testing.expectEqual(@as(u32, 0xfb), read_only.first_passthrough);
    try std.testing.expectEqual(@as(u32, 1), read_only.targets);
    f.pages[3][2] = translation | 3;
    const alias = scan(&f, region_begin, 1 << 1, &copies);
    try std.testing.expectEqual(State.complete, alias.state);
    try std.testing.expectEqual(@as(u32, 5), alias.targets);
    try std.testing.expect(read_only.digest != alias.digest);
    try std.testing.expectEqual(alias, scan(&f, region_begin, 1 << 1, &copies));
    try std.testing.expectEqual(State.format, scan(&f, region_begin, 1 << 2, &copies).state);
    f.pages[3][2] = region_end | 3;
    const outside = scan(&f, region_begin, 1 << 1, &copies);
    try std.testing.expectEqual(State.outside, outside.state);
    try std.testing.expectEqual(@as(u64, region_end), outside.stopped_page);
    f.pages[3][2] = region_begin | 3;
    try std.testing.expectEqual(State.format, scan(&f, region_begin, 1 << 1, &copies).state);
    f.pages[3][2] = 0;
    f.change_context_on_recheck = true;
    f.context_reads = 0;
    const changed = scan(&f, region_begin, 1 << 1, &copies);
    try std.testing.expectEqual(State.changed, changed.state);
    try std.testing.expectEqual(@as(u64, context), changed.stopped_page);
}

test "refuse a new table page at the existing snapshot budget" {
    const leaf_base = 0x773a6000;
    const Fixture = struct {
        tables: [4]Page = @splat(@splat(0)),
        empty: Page = @splat(0),
        leaf_reads: usize = 0,

        pub fn page(self: *@This(), address: u64) ?*const volatile Page {
            if (address >= leaf_base and address < leaf_base + max_pages * page_bytes) {
                self.leaf_reads += 1;
                return &self.empty;
            }
            if (address < region_begin or address >= region_begin + self.tables.len * page_bytes)
                return null;
            return &self.tables[(address - region_begin) / page_bytes];
        }
    };
    var f: Fixture = .{};
    var copies: [max_pages]Page = undefined;
    f.tables[0][0] = (region_begin + page_bytes) | 1;
    f.tables[1][0] = (region_begin + 2 * page_bytes) | 1;
    f.tables[1][1] = 1;
    f.tables[2][0] = (region_begin + 3 * page_bytes) | 3;
    for (0..max_pages) |index| f.tables[3][index] = (leaf_base + index * page_bytes) | 3;
    const result = scan(&f, region_begin, 1 << 1, &copies);
    try std.testing.expectEqual(State.budget, result.state);
    try std.testing.expectEqual(@as(u32, max_pages), result.pages);
    try std.testing.expectEqual(@as(usize, max_pages - f.tables.len), f.leaf_reads);
    try std.testing.expectEqual(@as(u64, leaf_base + f.leaf_reads * page_bytes), result.stopped_page);
}
