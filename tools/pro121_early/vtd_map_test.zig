const std = @import("std");
const t = std.testing;
const m = @import("vtd_map.zig");
const Kind = std.os.uefi.tables.MemoryType;
const page = 4096;
const root = 0x100123000;
const ir = 0x200456000;
const regs = m.Registers{ .root = root, .irta = ir + 15 };
var scratch: m.Scratch = undefined;

// Independent 48-byte wire fixture, including nonzero padding.
const Row = extern struct {
    kind: Kind = .acpi_memory_nvs,
    pad: u32 = 0x12345678,
    start: u64,
    virt: u64 = 0,
    pages: u64 = 1,
    attrs: u64 = 8,
    extra: u64 = 0xdeadbeef,
};
const pair = [_]Row{ .{ .start = ir, .pages = 256 }, .{ .start = root } };

fn snapshot(r: m.Registers, rows: []const Row) m.Snapshot {
    return .{ .regs = r, .map = .{ .version = 1, .stride = @sizeOf(Row), .bytes = std.mem.sliceAsBytes(rows) } };
}
fn check(r: m.Registers, rows: []const Row) !m.Report {
    const s = snapshot(r, rows);
    return m.compare(s, s, &scratch);
}

test "all 16 size fields with both EIME values, small tables occupy a whole page" {
    for (0..16) |s| {
        for ([_]bool{ false, true }) |eime| {
            const result = try check(.{ .root = root, .irta = ir | s | (@as(u64, @intFromBool(eime)) << 11) }, &pair);
            const bytes = @as(u64, 16) * (@as(u64, 1) << @intCast(s + 1));
            try t.expect(result.interrupt_bytes == bytes and result.eime == eime);
            try t.expect(result.root.pages == 1 and result.root.complete());
            try t.expect(result.interrupt.pages == (bytes + page - 1) / page and result.interrupt.complete());
            try t.expect(result.root.kind == .acpi_memory_nvs and result.interrupt.kind == .acpi_memory_nvs);
        }
    }
}

test "address bounds, overlap, alignment, unsupported translation mode and reserved bits" {
    const limit = 1 << 39;
    const end = limit - 256 * page;
    const top = try check(.{ .root = end - page, .irta = end + 15 }, &.{.{ .start = end - page, .pages = 257 }});
    try t.expect(top.root.complete() and top.interrupt.complete());
    const last = try check(.{ .root = limit - page, .irta = end - page + 15 }, &.{.{ .start = end - page, .pages = 257 }});
    try t.expect(last.root.complete() and last.interrupt.complete());
    for ([_]u64{ 0, limit, 0xfffffffffffff000 }) |bad| {
        try t.expectError(error.InvalidAddress, check(.{ .root = bad, .irta = ir }, &pair));
        try t.expectError(error.InvalidAddress, check(.{ .root = root, .irta = bad | 0x80f }, &pair));
    }
    try t.expectError(error.InvalidAddress, check(.{ .root = root, .irta = end + page + 15 }, &pair));
    for (0..256) |i| try t.expectError(error.TableOverlap, check(.{ .root = ir + i * page, .irta = ir + 15 }, &pair));
    for (0..12) |i| {
        const mask = @as(u64, 1) << @intCast(i);
        try t.expectError(error.UnsupportedEncoding, check(.{ .root = root | mask, .irta = ir }, &pair));
        if (i >= 4 and i < 11)
            try t.expectError(error.UnsupportedEncoding, check(.{ .root = root, .irta = ir | mask }, &pair));
    }
}

test "all page positions, gaps, mixed types, runtime or read-protected flags" {
    var rows: [257]Row = undefined;
    rows[0] = pair[1];
    for (rows[1..], 0..) |*row, i| row.* = .{ .start = ir + i * page };
    const all = try check(regs, &rows);
    try t.expect(all.interrupt.complete() and all.interrupt.segments == 256);
    for (rows[1..]) |*row| {
        const saved = row.*;
        row.start = 0;
        const gap = (try check(regs, &rows)).interrupt;
        try t.expect(!gap.complete() and gap.covered == 255 and gap.kind == .acpi_memory_nvs);
        row.* = saved;
        row.kind = .conventional_memory;
        const mixed = (try check(regs, &rows)).interrupt;
        try t.expect(mixed.complete() and mixed.kind == null);
        try t.expect(mixed.types == (1 << 10) | (1 << 7) and !mixed.other_type);
        row.* = saved;
        row.attrs |= 0x8000000000002000;
        const flags = (try check(regs, &rows)).interrupt;
        try t.expect(flags.complete() and flags.attrs_any == row.attrs and flags.attrs_all == 8);
        row.* = saved;
    }
    const missing = try check(regs, &.{.{ .start = 0 }});
    try t.expect(!missing.root.complete() and !missing.interrupt.complete());
    try t.expect(missing.root.kind == null and missing.interrupt.segments == 0);
}

test "retain type and attribute distinctions even for complete extents" {
    for ([_]u32{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0x77abc123, 0x800000ff }) |code| {
        var rows = pair;
        rows[0].kind = @enumFromInt(code);
        rows[0].attrs = 0x8000000000000001;
        const out = try check(regs, &rows);
        try t.expect(out.root.kind == .acpi_memory_nvs and out.root.attrs_any == 8);
        try t.expect(out.interrupt.other_type == (code >= 16));
        try t.expect(@intFromEnum(out.interrupt.kind.?) == code and out.interrupt.attrs_all == rows[0].attrs);
    }
}

test "changes in intersecting rows cannot hide behind equal summary counts" {
    const rows = [_]Row{ .{ .start = ir, .pages = 128 }, .{ .start = ir + 128 * page, .pages = 128 }, pair[1], .{ .start = 0 } };
    const a = snapshot(regs, &rows);
    var other = rows;
    const b = snapshot(regs, &other);
    other[0].pages += 1;
    other[1].start += page;
    other[1].pages -= 1;
    try t.expectError(error.DescriptorDrift, m.compare(a, b, &scratch));
    other = rows;
    other[2].pages += 1;
    try t.expectError(error.DescriptorDrift, m.compare(a, b, &scratch));
    other = rows;
    other[1].kind = .boot_services_data;
    try t.expectError(error.DescriptorDrift, m.compare(a, b, &scratch));
    other = rows;
    other[2].attrs ^= 1 << 63;
    try t.expectError(error.DescriptorDrift, m.compare(a, b, &scratch));
    try t.expectError(error.DescriptorDrift, m.compare(a, snapshot(regs, &pair), &scratch));
    other = rows;
    other[0].extra = 0;
    other[3].kind = .loader_code;
    std.mem.reverse(Row, &other);
    _ = try m.compare(a, b, &scratch);
    try t.expect(other[0].start == 0 and rows[0].start == ir);
}

test "register drift including high bits and equal page counts, wrong unit and status" {
    const a = snapshot(regs, &pair);
    inline for (std.meta.fields(m.Registers)) |field| {
        var b = a;
        @field(b.regs, field.name) ^= 1;
        try t.expectError(error.RegisterDrift, m.compare(a, b, &scratch));
        if (comptime !std.mem.eql(u8, field.name, "root") and !std.mem.eql(u8, field.name, "irta"))
            try t.expectError(error.UnexpectedProfile, m.compare(b, b, &scratch));
    }
    var b = a;
    b.regs.gsts = 0x41000000;
    try t.expectError(error.UnexpectedProfile, m.compare(b, b, &scratch));
    for ([_]u64{ 0x800, 1 << 32, page }) |mask| {
        b = a;
        b.regs.irta ^= mask;
        try t.expectError(error.RegisterDrift, m.compare(a, b, &scratch));
    }
    b = a;
    b.regs.root ^= 1 << 32;
    try t.expectError(error.RegisterDrift, m.compare(a, b, &scratch));
}

test "invalid wire map or overlapping descriptors in either snapshot" {
    const a = snapshot(regs, &pair);
    var b = a;
    b.map.version = 2;
    try t.expectError(error.InvalidMap, m.compare(a, b, &scratch));
    for ([_]usize{ 0, 32, 44, 264 }) |stride| {
        b = a;
        b.map.stride = stride;
        try t.expectError(error.InvalidMap, m.compare(b, a, &scratch));
    }
    for ([_]usize{ 0, 95 }) |len| {
        b = a;
        b.map.bytes = a.map.bytes[0..len];
        try t.expectError(error.InvalidMap, m.compare(a, b, &scratch));
    }
    for ([_]Row{ .{ .start = 1 }, .{ .start = 0, .pages = 0 }, .{ .start = 0xfffffffffffff000 }, .{ .start = 0, .pages = 1 << 52 } }) |bad|
        try t.expectError(error.InvalidDescriptor, check(regs, &.{ pair[0], pair[1], bad }));
    for ([_]Row{ pair[1], pair[0], .{ .start = ir + 255 * page, .pages = 2 } }) |bad|
        try t.expectError(error.AmbiguousMap, check(regs, &.{ pair[0], pair[1], bad }));
    try t.expectError(error.AmbiguousMap, check(regs, &.{ pair[0], pair[1], .{ .start = 0 }, .{ .start = 0 } }));
}

test "minimum and maximum descriptor stride, bounded map capacity" {
    for ([_]usize{ 40, 256 }) |stride| {
        var bytes = [_]u8{0xaa} ** 512;
        for (&pair, 0..) |*row, i| @memcpy(bytes[i * stride ..][0..40], std.mem.asBytes(row)[0..40]);
        var a = snapshot(regs, &pair);
        a.map.stride = stride;
        a.map.bytes = bytes[0 .. stride * 2];
        try t.expect((try m.compare(a, a, &scratch)).interrupt.complete());
    }
    var rows: [4097]Row = undefined;
    for (&rows, 0..) |*row, i| row.* = .{ .start = (4096 - i) * page };
    rows[0..2].* = pair;
    try t.expect((try check(regs, rows[0..4096])).interrupt.complete());
    try t.expectError(error.InvalidMap, check(regs, &rows));
}

test "previous reservation layout, including what a descriptor-only check cannot see" {
    // Numeric layout from reserve/preloader.zig. No table images or bytes.
    const arena = 0x120000000;
    const irq = arena + 255 * page;
    const r = m.Registers{ .root = arena, .irta = irq | 7 };
    var rows = [_]Row{
        .{ .start = arena, .pages = 11 },
        .{ .start = arena + 11 * page, .pages = 244, .kind = .conventional_memory },
        .{ .start = irq },
    };
    const baseline = try check(r, &rows);
    try t.expect(baseline.root.kind == .acpi_memory_nvs and baseline.interrupt.kind == .acpi_memory_nvs);
    try t.expect(baseline.interrupt_bytes == page and baseline.interrupt.pages == 1);
    rows[2].kind = .loader_data;
    const lost = try check(r, &rows);
    try t.expect(lost.root.complete() and lost.interrupt.complete() and lost.interrupt.kind == .loader_data);

    // Separate stable pair with ten other pages reclaimable. The same
    // report is possible since only the two named extents are checked.
    rows[2].kind = .acpi_memory_nvs;
    rows[0].pages = 1;
    rows[1].start = arena + page;
    rows[1].pages = 254;
    try t.expect(std.meta.eql(baseline, try check(r, &rows)));
}

test "Pro type zero report cannot detect loss of a separate child descriptor" {
    // Reproduce the photographed fields with synthetic, disjoint descriptors.
    const r = m.Registers{ .root = root, .irta = ir | 7 };
    var rows: [12]Row = undefined;
    for (&rows, 0..) |*row, i| row.* = .{
        .start = if (i == 11) ir else root + i * 2 * page,
        .kind = .reserved_memory_type,
        .attrs = 0xf,
    };
    const base = try check(r, &rows);
    try t.expect(!base.eime and base.interrupt_bytes == page);
    for ([_]m.Coverage{ base.root, base.interrupt }) |c| {
        try t.expect(c.complete() and c.pages == 1 and c.segments == 1);
        try t.expect(c.types == 1 and !c.other_type and c.kind == .reserved_memory_type);
        try t.expect(c.attrs_all == 0xf and c.attrs_any == 0xf);
    }
    for (0..12) |i| {
        var changed = rows;
        changed[i].kind = .loader_data;
        const a = snapshot(r, &rows);
        const b = snapshot(r, &changed);
        if (i == 0 or i == 11) {
            try t.expectError(error.DescriptorDrift, m.compare(a, b, &scratch));
        } else {
            try t.expect(std.meta.eql(base, try m.compare(a, b, &scratch)));
            try t.expect(std.meta.eql(base, try check(r, &changed)));
        }
    }
}
