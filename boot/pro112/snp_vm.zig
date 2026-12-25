// Disposable OVMF only. Exercise the firmware's own transmit queue before
// disconnect. All cases stop with both caller pages still reserved.
const std = @import("std");
const efi = std.os.uefi;
const fixture = @import("release_vm.zig");
const Net = efi.protocol.SimpleNetwork;
const base = 0x10000000;
const page = 4096;

// Compare pointer identities, never counts alone. This fixture submits each
// buffer once, with no reuse. Zero denotes an empty GetStatus result.
fn reconcile(submitted: []const usize, returned: []const usize) !void {
    if (submitted.len == 0 or submitted.len > 2) return error.InvalidSubmissions;
    var seen = [_]bool{false} ** 2;
    for (submitted, 0..) |addr, i| {
        if (addr == 0 or std.mem.indexOfScalar(usize, submitted[0..i], addr) != null)
            return error.InvalidSubmissions;
    }
    for (returned, 0..) |addr, i| {
        if (addr == 0) {
            if (i + 1 != returned.len) return error.AfterEmpty;
            if (i != submitted.len) return error.MissingReturn;
            return;
        }
        const index = std.mem.indexOfScalar(usize, submitted, addr) orelse return error.UnknownReturn;
        if (seen[index]) return error.DuplicateReturn;
        seen[index] = true;
    }
    if (returned.len != submitted.len) return error.MissingReturn;
    return error.NoTerminator;
}

test "one return per distinct submission and a final empty status" {
    const expect = std.testing.expectError;
    const pair = &[_]usize{ 1, 2 };
    try reconcile(pair, &.{ 2, 1, 0 });
    try expect(error.MissingReturn, reconcile(pair, &.{1}));
    try expect(error.MissingReturn, reconcile(pair, &.{ 1, 0 }));
    try expect(error.UnknownReturn, reconcile(&.{1}, &.{ 1, 2, 0 }));
    try expect(error.UnknownReturn, reconcile(pair, &.{ 1, 3, 0 }));
    try expect(error.DuplicateReturn, reconcile(pair, &.{ 1, 1, 0 }));
    try expect(error.InvalidSubmissions, reconcile(&.{ 1, 1 }, &.{ 1, 0 }));
    try expect(error.InvalidSubmissions, reconcile(&.{}, &.{0}));
    try expect(error.AfterEmpty, reconcile(pair, &.{ 0, 1, 2 }));
    try expect(error.NoTerminator, reconcile(pair, pair));
}

// A caller can have an internally consistent subset. Require the original
// producer's complete list independently of the caller's GetStatus results.
fn checkHistory(producer: ?[]const usize, known: []const usize, receipts: []const usize) !void {
    try reconcile(known, receipts);
    const original = producer orelse return error.NoHistory;
    if (!std.mem.eql(usize, original, known)) return error.IncompleteHistory;
}

test "a second consumer can leave a locally balanced subset" {
    const expect = std.testing.expectError;
    try reconcile(&.{1}, &.{ 1, 0 });
    try expect(error.NoHistory, checkHistory(null, &.{1}, &.{ 1, 0 }));
    try expect(error.IncompleteHistory, checkHistory(&.{ 1, 2 }, &.{1}, &.{ 1, 0 }));
    try expect(error.IncompleteHistory, checkHistory(&.{ 1, 3 }, &.{ 1, 2 }, &.{ 1, 2, 0 }));
    try checkHistory(&.{ 1, 2 }, &.{ 1, 2 }, &.{ 2, 1, 0 });
}

fn receiveBuffer(net: *Net) !usize {
    var ptr: ?[*]u8 = null;
    try net.getStatus(null, &ptr);
    return @intFromPtr(ptr);
}

pub fn run(bs: *efi.tables.BootServices, handles: [3]efi.Handle, scenario: fixture.Scenario) !void {
    var nets: [3]*Net = undefined;
    for (handles, 0..) |h, i| {
        const net = try bs.openProtocol(Net, h, .{ .get_protocol = .{ .agent = efi.handle } }) orelse return error.NoNetwork;
        if (net.mode.state != .initialized or net.mode.media_header_size != 14 or
            net.mode.max_packet_size < 64 or (i != 0 and nets[0] != net)) return error.NetworkProfile;
        nets[i] = net;
    }
    const pages = try bs.allocatePages(.{ .address = @ptrFromInt(base) }, .loader_data, 3);
    const bytes = std.mem.sliceAsBytes(pages);
    if (@intFromPtr(bytes.ptr) != base) return error.WrongArena;
    @memset(bytes, 0);
    const records: *volatile [8]usize = @ptrFromInt(base + 2 * page);
    // Keep the three opens until VM destruction. The caller already raised
    // TPL before connecting the controller to exclude callback activity.
    if (try receiveBuffer(nets[2]) != 0) return error.PriorReturn;
    var submitted: [2]usize = undefined;
    for (0..2) |i| {
        const frame = bytes[page * i ..][0..64];
        const header = [_]u8{ 0x52, 0x54, 0, 1, 2, 4, 0x52, 0x54, 0, 1, 2, 3, 0x88, 0xb5 };
        @memcpy(frame[0..header.len], &header);
        frame[14] = @intCast(i + 1);
        try nets[i].transmit(0, frame, null, null, null);
        submitted[i] = @intFromPtr(frame.ptr);
        records[i] = submitted[i];
    }
    // Model loss of the predecessor's last submission record, or interruption
    // after recycling only the first buffer. Keep the original log for qtest.
    const split = scenario == .snp_split;
    const known: usize = if (scenario == .snp_unknown or split) 1 else 2;
    const calls: usize = if (scenario == .snp_missing) 1 else if (split) 2 else 3;
    records[2] = known;
    var receipts: [3]usize = undefined;
    for (0..calls) |i| {
        // The second alias consumes one return outside the caller's view.
        if (split and i == 1) records[7] = try receiveBuffer(nets[1]);
        receipts[i] = try receiveBuffer(nets[2]);
        records[3 + i] = receipts[i];
        records[6] = i + 1;
    }
    const result = if (checkHistory(&submitted, submitted[0..known], receipts[0..calls])) |_| "matched" else |err| @errorName(err);
    fixture.log("snp handles=3 instances=1 sent=2 known={d} caller_polls={d} result={s} pinned=3 disconnect=0", .{ known, calls, result });
    fixture.halt();
}
