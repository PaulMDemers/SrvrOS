const std = @import("std");

pub const region_begin = 0x8afa7000;
pub const region_end = 0x8afdf000;
pub const max_pages = 128;
const max_writers = 128;
const page_bytes = 4096;
const address_bits: u64 = 0x000ffffffffff000;
const physical_limit = 1 << 39;
const digest_basis = 14695981039346656037;
pub const Page = [512]u64;
const State = enum(u32) { unavailable = 1, complete, outside, format, budget, changed, writer_budget };

pub const Summary = extern struct {
    magic: [4]u8 = "PVA3".*,
    state: State = .unavailable,
    pages: u32 = 0,
    contexts: u32 = 0,
    translated: u32 = 0,
    passthrough: u32 = 0,
    device_tlb: u32 = 0,
    targets: u32 = 0,
    digest: u64 = digest_basis,
    root: u64 = 0,
    stopped_page: u64 = 0,
    first_writer: u32 = 0,
    first_passthrough: u32 = 0,
};

pub const Writers = extern struct {
    magic: [4]u8 = "PVW1".*,
    count: u32 = 0,
    digest: u64 = digest_basis,
    // Low 16 bits hold the requester ID, followed by its three target bits.
    entries: [max_writers]u32 = @splat(0),
};

pub const Result = struct {
    summary: Summary,
    writers: Writers = .{},
    slot_context: ?SlotContext = null,
};

pub const SlotContext = [8][2]u64;

comptime {
    if (@sizeOf(Summary) != 64) @compileError("Unexpected EFI peer audit layout");
    if (@sizeOf(Writers) != 528) @compileError("Unexpected EFI peer writer layout");
}

pub fn scan(reader: anytype, root: u64, agaw: u5, copies: *[max_pages]Page) Result {
    var walker: Walker(@TypeOf(reader)) = .{
        .reader = reader, .agaw = agaw, .copies = copies, .summary = .{ .root = root },
    };
    walker.readRoot(root) catch |err| {
        walker.summary.state = switch (err) {
            error.Outside => .outside,
            error.Format => .format,
            error.Budget => .budget,
            error.WriterBudget => .writer_budget,
        };
        return walker.result();
    };
    for (walker.sources[0..walker.summary.pages], copies[0..walker.summary.pages]) |address, *copy| {
        const words = reader.page(address) orelse {
            walker.summary.state = .outside;
            walker.summary.stopped_page = address;
            return walker.result();
        };
        for (copy, 0..) |word, index| {
            if (word == words[index]) continue;
            walker.summary.state = .changed;
            walker.summary.stopped_page = address;
            return walker.result();
        }
    }
    walker.summary.state = .complete;
    return walker.result();
}

fn Walker(comptime Reader: type) type {
    return struct {
        const Self = @This();
        const Error = error{ Outside, Format, Budget, WriterBudget };
        const Slot = struct { role: u8, checked: bool = false, writable_targets: ?u8 = null };

        reader: Reader,
        agaw: u5,
        copies: *[max_pages]Page,
        summary: Summary,
        writers: Writers = .{},
        slot_context: ?SlotContext = null,
        sources: [max_pages]u64 = undefined,
        slots: [max_pages]Slot = undefined,

        fn result(self: *Self) Result {
            self.writers.digest = self.summary.digest;
            return .{ .summary = self.summary, .writers = self.writers, .slot_context = self.slot_context };
        }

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
            if (bus == 0) self.slot_context = @bitCast(words[0x20..0x30].*);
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
                var targets: u8 = 0;
                const walk = self.readTranslation(low & address_bits, @intCast(aw + 2), true, &targets);
                if (targets != 0) {
                    if (self.writers.count == max_writers) {
                        try walk;
                        self.summary.stopped_page = address;
                        return error.WriterBudget;
                    }
                    self.writers.entries[self.writers.count] = (requester - 1) | (@as(u32, targets) << 16);
                    self.writers.count += 1;
                    self.summary.targets |= targets;
                    if (self.summary.first_writer == 0) self.summary.first_writer = requester;
                }
                try walk;
            }
        }

        fn readTranslation(self: *Self, address: u64, level: u8, writable: bool, targets: *u8) Error!void {
            const index = try self.page(address, level);
            const slot = &self.slots[index];
            if (!writable and slot.checked) return;
            if (writable) {
                if (slot.writable_targets) |cached| {
                    targets.* |= cached;
                    return;
                }
            }
            var found: u8 = 0;
            defer targets.* |= found;
            const words = &self.copies[index];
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
                    if (writes) found |= targetMask(physical, physical + bytes);
                } else {
                    try self.readTranslation(physical, level - 1, writes, &found);
                }
            }
            slot.checked = true;
            if (writable) slot.writable_targets = found;
        }

        fn targetMask(start: u64, end: u64) u8 {
            // GMADR, GTTMMADR and the complete reserved graphics backing interval.
            return @as(u8, @intFromBool(start < 0xc0000000 and 0xb0000000 < end)) |
                (@as(u8, @intFromBool(start < 0xc1000000 and 0xc0000000 < end)) << 1) |
                (@as(u8, @intFromBool(start < 0x90000000 and 0x8b800000 < end)) << 2);
        }
    };
}

test "legacy tables honor the complete write path and identify passthrough" {
    const context = 0x7877f000;
    const translation = 0x773a6000;
    const Fixture = struct {
        pages: [7]Page = @splat(@splat(0)),
        change_context_on_recheck: bool = false,
        context_reads: u8 = 0,
        translation_reads: usize = 0,

        pub fn page(self: *@This(), address: u64) ?*const volatile Page {
            if (address == context) {
                self.context_reads += 1;
                if (self.change_context_on_recheck and self.context_reads == 2) self.pages[1][50] = 1;
                return &self.pages[1];
            }
            if (address == translation) {
                self.translation_reads += 1;
                return &self.pages[4];
            }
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
    const read_only = scan(&f, region_begin, 1 << 1, &copies).summary;
    try std.testing.expectEqual(State.complete, read_only.state);
    try std.testing.expectEqual(@as(u32, 5), read_only.pages);
    try std.testing.expectEqual(@as(u32, 2), read_only.contexts);
    try std.testing.expectEqual(@as(u32, 1), read_only.translated);
    try std.testing.expectEqual(@as(u32, 1), read_only.passthrough);
    try std.testing.expectEqual(@as(u32, 0xa1), read_only.first_writer);
    try std.testing.expectEqual(@as(u32, 0xfb), read_only.first_passthrough);
    try std.testing.expectEqual(@as(u32, 1), read_only.targets);
    f.pages[3][2] = translation | 3;
    const alias = scan(&f, region_begin, 1 << 1, &copies).summary;
    try std.testing.expectEqual(State.complete, alias.state);
    try std.testing.expectEqual(@as(u32, 5), alias.targets);
    try std.testing.expect(read_only.digest != alias.digest);
    try std.testing.expectEqual(alias, scan(&f, region_begin, 1 << 1, &copies).summary);
    try std.testing.expectEqual(State.format, scan(&f, region_begin, 1 << 2, &copies).summary.state);
    f.pages[3][2] = region_end | 3;
    const outside = scan(&f, region_begin, 1 << 1, &copies).summary;
    try std.testing.expectEqual(State.outside, outside.state);
    try std.testing.expectEqual(@as(u64, region_end), outside.stopped_page);
    f.pages[3][2] = region_begin | 3;
    try std.testing.expectEqual(State.format, scan(&f, region_begin, 1 << 1, &copies).summary.state);
    f.pages[3][2] = 0;
    f.change_context_on_recheck = true;
    f.context_reads = 0;
    const changed = scan(&f, region_begin, 1 << 1, &copies).summary;
    try std.testing.expectEqual(State.changed, changed.state);
    try std.testing.expectEqual(@as(u64, context), changed.stopped_page);

    f.change_context_on_recheck = false;
    f.pages[1][50] = 0;
    f.pages[1][2 * 0xa1] = f.pages[1][2 * 0xa0];
    f.pages[1][2 * 0xa1 + 1] = 1;
    f.pages[1][2 * 0xa2] = (region_begin + 5 * page_bytes) | 1;
    f.pages[1][2 * 0xa2 + 1] = 1;
    f.pages[3][2] = translation | 3;
    f.pages[5][0] = (region_begin + 6 * page_bytes) | 3;
    f.pages[6][0] = translation | 1;
    f.pages[6][1] = 0xc0000083;
    f.translation_reads = 0;
    const shared = scan(&f, region_begin, 1 << 1, &copies);
    try std.testing.expectEqual(State.complete, shared.summary.state);
    try std.testing.expectEqual(@as(u32, 7), shared.summary.targets);
    try std.testing.expectEqual(@as(u32, 3), shared.writers.count);
    try std.testing.expectEqualSlices(u32, &.{ 0x500a0, 0x500a1, 0x200a2 }, shared.writers.entries[0..3]);
    try std.testing.expectEqual(@as(usize, 2), f.translation_reads);
    try std.testing.expectEqual(shared.summary.digest, shared.writers.digest);
    f.pages[1][0x20] = f.pages[1][2 * 0xa0];
    f.pages[1][0x21] = 1;
    const routed = scan(&f, region_begin, 1 << 1, &copies);
    try std.testing.expectEqual([2]u64{ f.pages[1][0x20], 1 }, routed.slot_context.?[0]);

    for (0..max_writers + 1) |rid| {
        f.pages[1][rid * 2] = f.pages[1][2 * 0xa0];
        f.pages[1][rid * 2 + 1] = 1;
    }
    const overflow = scan(&f, region_begin, 1 << 1, &copies);
    try std.testing.expectEqual(State.writer_budget, overflow.summary.state);
    try std.testing.expectEqual(@as(u64, context), overflow.summary.stopped_page);
    try std.testing.expectEqual(@as(u32, max_writers), overflow.writers.count);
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
    const result = scan(&f, region_begin, 1 << 1, &copies).summary;
    try std.testing.expectEqual(State.budget, result.state);
    try std.testing.expectEqual(@as(u32, max_pages), result.pages);
    try std.testing.expectEqual(@as(usize, max_pages - f.tables.len), f.leaf_reads);
    try std.testing.expectEqual(@as(u64, leaf_base + f.leaf_reads * page_bytes), result.stopped_page);
}
