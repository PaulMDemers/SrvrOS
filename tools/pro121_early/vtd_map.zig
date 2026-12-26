// Simulation only. Integer ranges are compared with caller-supplied EFI map
// bytes. No reader, pointer conversion, page reservation or ownership decision.
const std = @import("std");
const tables = std.os.uefi.tables;
const Descriptor = tables.MemoryDescriptor;
const page = 4096;
const limit = 1 << 39;
const max_rows = 4096;

pub const Registers = struct {
    version: u32 = 0x10,
    cap: u64 = 0x00d2008c20660462,
    ecap: u64 = 0x00f010da,
    gsts: u32 = 0xc3000000,
    root: u64,
    irta: u64,
};

pub const Map = struct { bytes: []const u8, stride: usize, version: u32 };
pub const Snapshot = struct { regs: Registers, map: Map };

const Range = struct {
    start: u64,
    end: u64,

    fn intersects(a: Range, b: Range) bool {
        return a.start < b.end and b.start < a.end;
    }
};

const Extents = struct {
    root: Range,
    interrupt: Range,
    bytes: u64,

    fn decode(r: Registers) !Extents {
        if (r.version != 0x10 or r.cap != 0x00d2008c20660462 or
            r.ecap != 0x00f010da or r.gsts != 0xc3000000) return error.UnexpectedProfile;

        // Legacy RTADDR only. IRTA bit 11 is EIME and bits 3:0 encode
        // 2^(S+1) sixteen-byte entries. Include the whole last EFI page.
        if (r.root & 0xfff != 0 or r.irta & 0x7f0 != 0) return error.UnsupportedEncoding;
        const base = r.irta & ~@as(u64, 0xfff);
        const bytes = @as(u64, 32) << @intCast(r.irta & 15);
        const span = @max(page, bytes);
        if (r.root == 0 or base == 0 or r.root > limit - page or
            base > limit - span) return error.InvalidAddress;
        const root = Range{ .start = r.root, .end = r.root + page };
        const interrupt = Range{ .start = base, .end = base + span };
        if (root.intersects(interrupt)) return error.TableOverlap;
        return .{ .root = root, .interrupt = interrupt, .bytes = bytes };
    }
};

const Row = struct {
    range: Range,
    kind: tables.MemoryType,
    attrs: u64,

    fn less(_: void, a: Row, b: Row) bool {
        return a.range.start < b.range.start;
    }

    fn field(comptime T: type, raw: []const u8, comptime name: []const u8) T {
        return std.mem.readInt(T, raw[@offsetOf(Descriptor, name)..][0..@sizeOf(T)], .little);
    }

    fn parse(raw: []const u8) !Row {
        const start = field(u64, raw, "physical_start");
        const pages = field(u64, raw, "number_of_pages");
        if (start % page != 0 or pages == 0 or
            pages > (std.math.maxInt(u64) - start) / page) return error.InvalidDescriptor;
        return .{
            .range = .{ .start = start, .end = start + pages * page },
            .kind = @enumFromInt(field(u32, raw, "type")),
            .attrs = field(u64, raw, "attribute"),
        };
    }
};

// Caller-owned so the EFI guest needs neither a large stack nor pool calls
// between snapshots. At most 257 disjoint rows can touch the two ranges.
pub const Scratch = struct {
    rows: [max_rows]Row,
    prior: [257]Row,

    fn select(self: *Scratch, map: Map, extents: Extents) ![]const Row {
        if (map.version != 1 or map.stride < @sizeOf(Descriptor) or map.stride > 256 or
            map.stride % 8 != 0 or map.bytes.len == 0 or map.bytes.len % map.stride != 0 or
            map.bytes.len / map.stride > max_rows) return error.InvalidMap;

        const rows = self.rows[0 .. map.bytes.len / map.stride];
        for (rows, 0..) |*row, i| row.* = try Row.parse(map.bytes[i * map.stride ..][0..map.stride]);
        std.mem.sortUnstable(Row, rows, {}, Row.less);
        var end: u64 = 0;
        var n: usize = 0;
        for (rows) |row| {
            if (row.range.start < end) return error.AmbiguousMap;
            end = row.range.end;
            if (row.range.intersects(extents.root) or row.range.intersects(extents.interrupt)) {
                if (n == self.prior.len) return error.AmbiguousMap;
                rows[n] = row;
                n += 1;
            }
        }
        return rows[0..n];
    }
};

pub const Coverage = struct {
    pages: u16,
    covered: u16 = 0,
    segments: u16 = 0,
    // Null when absent or mixed. Attribute masks preserve differences
    // (including runtime and protection bits) even for uniform types.
    kind: ?tables.MemoryType = null,
    // Preserve the standard types involved in mixed coverage.
    types: u16 = 0,
    other_type: bool = false,
    attrs_any: u64 = 0,
    attrs_all: u64 = 0,

    pub fn complete(self: Coverage) bool {
        return self.pages == self.covered;
    }

    fn measure(target: Range, rows: []const Row) Coverage {
        var out = Coverage{ .pages = @intCast((target.end - target.start) / page) };
        for (rows) |row| {
            if (!row.range.intersects(target)) continue;
            const start = @max(row.range.start, target.start);
            const end = @min(row.range.end, target.end);
            out.covered += @intCast((end - start) / page);
            if (out.segments == 0) {
                out.kind = row.kind;
                out.attrs_all = row.attrs;
            } else if (out.kind != row.kind) out.kind = null;
            const code = @intFromEnum(row.kind);
            if (code < 16) {
                out.types |= @as(u16, 1) << @intCast(code);
            } else out.other_type = true;
            out.attrs_any |= row.attrs;
            out.attrs_all &= row.attrs;
            out.segments += 1;
        }
        return out;
    }
};

pub const Report = struct {
    root: Coverage,
    interrupt: Coverage,
    interrupt_bytes: u64,
    eime: bool,
};

// Gaps are reportable facts. No result, including two complete NVS spans,
// authorizes a table access. Compare exact intersecting physical rows before
// summarizing so equal counts cannot hide boundary, type or flag changes.
pub fn compare(a: Snapshot, b: Snapshot, scratch: *Scratch) !Report {
    if (!std.meta.eql(a.regs, b.regs)) return error.RegisterDrift;
    const extents = try Extents.decode(a.regs);
    const first = try scratch.select(a.map, extents);
    const prior = scratch.prior[0..first.len];
    @memcpy(prior, first);
    const second = try scratch.select(b.map, extents);
    if (prior.len != second.len) return error.DescriptorDrift;
    for (prior, second) |x, y| if (!std.meta.eql(x, y)) return error.DescriptorDrift;

    return .{
        .root = Coverage.measure(extents.root, second),
        .interrupt = Coverage.measure(extents.interrupt, second),
        .interrupt_bytes = extents.bytes,
        .eime = a.regs.irta & 0x800 != 0,
    };
}
