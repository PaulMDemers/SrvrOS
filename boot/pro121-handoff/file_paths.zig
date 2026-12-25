// Only scalar outcomes and a single unambiguous FV file ID may leave EFI.
// POV3 uses the upper three bits in each status byte to record marked nodes.
const std = @import("std");
const efi = std.os.uefi;
const Handle = efi.Handle;
const Services = efi.tables.BootServices;
const Entry = efi.tables.ProtocolInformationEntry;
const Loaded = efi.protocol.LoadedImage;
const Status = enum(u32) {
    null_path = 1,
    empty = 2,
    no_file = 3,
    fv_file = 4,
    zero_id = 5,
    duplicate = 6,
    bad_file_size = 7,
    malformed = 8,
    bad_end = 9,
    multi_instance = 10,
    limit = 11,
    absent_protocol = 12,
    media_path = 13,
    vendor = 14,
    memory_map = 15,
    unpacked = 16,
};
const Id = [4]u32;
const marked_file = 0x20;
const marked_end = 0x40;
const marked_other = 0x80;
const Observation = struct {
    status: Status,
    file: Id = @splat(0),
    marks: u32 = 0,

    fn code(self: Observation) u32 {
        return @intFromEnum(self.status) | self.marks;
    }
};

// GNU-EFI UnpackDevicePath sets bit 7 and can round the declared size
// up to an alignment boundary. Never round a cursor or trim payload.
// Accept only exact sizes or the marked, zero-padded 8-byte form.
fn fixed(node: [*]const u8, n: usize, size: usize) bool {
    if (n == size) return true;
    return node[0] & 0x80 != 0 and n == std.mem.alignForward(usize, size, 8) and std.mem.allEqual(u8, node[size..n], 0);
}
const max_bytes = 1024;

// Keep the same node/byte limits as the controller path parser. Only read
// headers and exact-size FV file IDs. Never follow or copy file names.
fn inspect(raw: ?[*]const u8, capacity: usize) Observation {
    var marks: u32 = 0;
    var result = walk(raw, capacity, &marks);
    result.marks = marks;
    return result;
}

fn walk(raw: ?[*]const u8, capacity: usize, marks: *u32) Observation {
    const p = raw orelse return .{ .status = .null_path };
    const bound: usize = @min(capacity, max_bytes);
    if (@intFromPtr(p) > std.math.maxInt(usize) - bound) return .{ .status = .limit };
    var pos: usize = 0;
    var file: ?Id = null;
    var kind: Status = .no_file;
    for (0..64) |_| {
        if (bound - pos < 4) return .{ .status = .limit };
        const node = p + pos;
        const t = node[0] & 0x7f;
        const sub = node[1];
        const marked = node[0] & 0x80 != 0;
        if (marked) {
            if (t == 0x7f) marks.* |= marked_end else if (t == 4 and sub == 6) marks.* |= marked_file else marks.* |= marked_other;
        }
        const n = std.mem.readInt(u16, node[2..4], .little);
        if (n < 4) return .{ .status = .malformed };
        if (n > bound - pos) return .{ .status = .limit };
        if (t == 0x7f) {
            if (!fixed(node, n, 4)) return .{ .status = .bad_end };
            if (sub == 1) return .{ .status = .multi_instance };
            if (sub != 255) return .{ .status = .bad_end };
            if (file) |id| return .{ .status = .fv_file, .file = id };
            return .{ .status = if (pos == 0) .empty else kind };
        }
        if (t == 4 and sub == 6) {
            if (!fixed(node, n, 20)) return .{ .status = .bad_file_size };
            if (file != null) return .{ .status = .duplicate };
            if (std.mem.allEqual(u8, node[4..20], 0)) return .{ .status = .zero_id };
            file = std.mem.bytesToValue(Id, node[4..20]);
        } else if (t == 4 and sub == 7) {
            if (!fixed(node, n, 20)) return .{ .status = .malformed };
        } else if (t == 4 and sub == 4) {
            kind = .media_path;
        } else if ((t == 1 and sub == 4) or (t == 3 and sub == 10) or (t == 4 and sub == 3)) {
            kind = .vendor;
        } else if (t == 1 and sub == 3) {
            kind = .memory_map;
        } else if ((t == 1 and sub == 1 and (!fixed(node, n, 6) or node[4] > 7 or node[5] > 31)) or
            (t == 2 and sub == 3 and (n < 8 or n % 4 != 0)))
        {
            return .{ .status = .malformed };
        } else if (marked and !(t == 1 and sub == 1) and !(t == 2 and sub == 3)) {
            return .{ .status = .unpacked };
        }
        pos += n;
    }
    return .{ .status = .limit };
}

pub fn relative(image: *const Loaded) Observation {
    const path: *const ?*efi.protocol.DevicePath = @ptrCast(&image.file_path);
    return inspect(@ptrCast(path.*), max_bytes);
}

// UEFI 2.10 section 9.2. The protocol may be installed with a NULL
// interface. Do not conflate that case with an absent protocol.
const full_guid align(8) = efi.Guid{
    .time_low = 0xbc62157e,
    .time_mid = 0x3e33,
    .time_high_and_version = 0x4fec,
    .clock_seq_high_and_reserved = 0x99,
    .clock_seq_low = 0x20,
    .node = .{ 0x2d, 0x3b, 0x36, 0xd7, 0x50, 0xdf },
};
fn installed(bs: *Services, h: Handle) !bool {
    const enumerate: *const fn (Handle, *?[*]?*const efi.Guid, *usize) callconv(efi.cc) efi.Status =
        @ptrCast(bs._protocolsPerHandle);
    var ptr: ?[*]?*const efi.Guid = null;
    var count: usize = 0;
    if (enumerate(h, &ptr, &count) != .success) return error.Protocols;
    const list = ptr orelse return error.NoBuffer;
    defer bs.freePool(@ptrCast(list)) catch {};
    if (count == 0 or count > 64) return error.Limit;
    var found = false;
    for (list[0..count]) |item| {
        const id = item orelse return error.NoGuid;
        if (!id.eql(full_guid)) continue;
        if (found) return error.Duplicate;
        found = true;
    }
    return found;
}

pub fn full(bs: *Services, h: Handle, comptime get: anytype, comptime compare: anytype, before: []Entry, after: []Entry) !Observation {
    if (!try installed(bs, h)) {
        if (try installed(bs, h)) return error.Drift;
        return .{ .status = .absent_protocol };
    }
    const n = try get(bs, h, &full_guid, before);
    _ = try compare(before[0..n], before[0..n], efi.handle);
    var interface: ?*anyopaque = null;
    const result = bs._openProtocol(h, &full_guid, &interface, null, null, .get_protocol);
    const obs = if (result == .success) inspect(@ptrCast(interface), max_bytes) else null;
    const m = try get(bs, h, &full_guid, after);
    _ = try compare(before[0..n], after[0..m], efi.handle);
    if (!try installed(bs, h)) return error.Drift;
    return obs orelse error.ImagePath;
}

pub fn merge(image: anytype, a: Observation, b: Observation) !void {
    if (a.status == .fv_file and b.status == .fv_file and !std.meta.eql(a.file, b.file))
        return error.FileIdConflict;
    image.flags |= (a.code() << 8) | (b.code() << 16);
    image.file = if (a.status == .fv_file) a.file else b.file;
}

fn read(bytes: []const u8) Observation {
    return inspect(bytes.ptr, bytes.len);
}

test "bounded file paths classify null, empty, unsupported and invalid sources" {
    const end = [_]u8{ 127, 255, 4, 0 };
    const expect = std.testing.expect;
    try expect(inspect(null, max_bytes).status == .null_path);
    try expect(read(&end).status == .empty);
    try expect(read(&([_]u8{ 1, 1, 6, 0, 0, 2 } ++ end)).status == .no_file);
    try expect(read(&([_]u8{ 4, 4, 6, 0, 0, 0 } ++ end)).status == .media_path);
    try expect(read(&([_]u8{ 1, 4, 20, 0 } ++ ([_]u8{1} ** 16) ++ end)).status == .vendor);
    try expect(read(&([_]u8{ 1, 3, 24, 0 } ++ ([_]u8{1} ** 20) ++ end)).status == .memory_map);
    try expect(read(&.{ 4, 6, 3, 0 }).status == .malformed);
    try expect(read(&.{ 4, 6, 4, 0 }).status == .bad_file_size);
    try expect(read(&.{ 4, 6, 20, 0 }).status == .limit);
    try expect(read(&.{ 127, 1, 4, 0 }).status == .multi_instance);
    try expect(read(&.{ 127, 0, 4, 0 }).status == .bad_end);
    try expect(read(&.{ 0x84, 6, 4, 0 }).status == .bad_file_size);
    try expect(read(&([_]u8{ 4, 4, 4, 0 } ** 64 ++ end)).status == .limit);
    try expect(read(&([_]u8{ 4, 4, 0, 4 } ++ ([_]u8{0} ** 1020) ++ end)).status == .limit);
}

test "Air file ID, full-path fallback, ambiguity, truncation and disagreement" {
    const end = [_]u8{ 127, 255, 4, 0 };
    const fv = [_]u8{ 4, 6, 20, 0, 0x1b, 0xe5, 0xb4, 0x0c, 0xca, 0xa3, 0xfe, 0x4a, 0xb5, 0xb6, 0xcb, 0x38, 0x7e, 0xd1, 0xae, 0xe3 };
    const expect = std.testing.expect;
    const a = read(&(fv ++ end));
    try expect(a.status == .fv_file and a.file[0] == 0x0cb4e51b);
    const b = read(&([_]u8{ 1, 1, 6, 0, 0, 2 } ++ fv ++ end));
    try expect(std.meta.eql(a, b));
    try expect(read(&([_]u8{ 4, 6, 20, 0 } ++ ([_]u8{0} ** 16) ++ end)).status == .zero_id);
    try expect(read(&(fv ++ fv ++ end)).status == .duplicate);
    const truncated = read(&fv);
    try expect(truncated.status == .limit and std.meta.eql(truncated.file, @as(Id, @splat(0))));
    var img = struct { flags: u32 = 3, file: Id = @splat(0) }{};
    try merge(&img, .{ .status = .empty }, b);
    try expect(img.flags == 0x040203 and std.meta.eql(img.file, a.file));
    var different = b;
    different.file[1] ^= 1;
    try std.testing.expectError(error.FileIdConflict, merge(&img, a, different));
}

test "marked FV file and end nodes including mixed and 8-byte aligned layouts" {
    const expect = std.testing.expect;
    const fv = [_]u8{ 4, 6, 20, 0, 0xa4, 0xaf, 0xde, 0x4d, 0x80, 0xf4, 0x9d, 0x4b, 0x88, 0x9b, 0x1e, 0x3a, 0xe6, 0x60, 0x5b, 0xd6 };
    const end = [_]u8{ 127, 255, 4, 0 };
    const legacy = [_]u8{ 255, 255, 4, 0 };
    const aligned_end = [_]u8{ 255, 255, 8, 0, 0, 0, 0, 0 };
    const flagged = [_]u8{ 0x84, 6, 20, 0 } ++ fv[4..].*;
    const padded = [_]u8{ 0x84, 6, 24, 0 } ++ fv[4..].* ++ [_]u8{0} ** 4;
    const pci = [_]u8{ 0x81, 1, 8, 0, 0, 2, 0, 0 };
    const id = read(&(fv ++ end)).file;
    try expect(id[0] == 0x4ddeafa4);
    try expect(read(&legacy).code() == marked_end + 2);
    try expect(read(&(fv ++ legacy)).code() == marked_end + 4);
    try expect(read(&(flagged ++ end)).code() == marked_file + 4);
    const valid = pci ++ padded ++ aligned_end;
    const obs = read(&valid);
    try expect(obs.code() == marked_other + marked_file + marked_end + 4 and std.meta.eql(obs.file, id));
    for (0..valid.len) |len| {
        const v = read(valid[0..len]);
        try expect(v.status != .fv_file and std.meta.eql(v.file, @as(Id, @splat(0))));
    }
    var dirty = valid;
    dirty[pci.len + 20] = 1;
    try expect(read(&dirty).status == .bad_file_size);
    dirty = valid;
    dirty[valid.len - 1] = 1;
    try expect(read(&dirty).status == .bad_end);
    dirty = valid;
    dirty[pci.len] = 4;
    try expect(read(&dirty).status == .bad_file_size);
    try expect(read(&(fv ++ padded ++ legacy)).status == .duplicate);
    try expect(read(&(flagged ++ [_]u8{ 255, 1, 4, 0 })).status == .multi_instance);
    try expect(read(&([_]u8{ 0x86, 1, 4, 0 } ++ fv ++ end)).status == .unpacked);
    var img = struct { flags: u32 = 1, file: Id = @splat(0) }{};
    try merge(&img, obs, read(&(fv ++ legacy)));
    try expect(img.flags == 0x44e401 and std.meta.eql(img.file, id));
}
