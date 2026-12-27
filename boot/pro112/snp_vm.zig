// Disposable OVMF only. Exercise the firmware's own transmit queue before
// disconnect. All cases stop with both caller pages still reserved.
const std = @import("std");
const efi = std.os.uefi;
const fixture = @import("release_vm.zig");
const Net = efi.protocol.SimpleNetwork;
const Gate = @import("snp_gate.zig").Gate;
const base = 0x10000000;
const page = 4096;

test {
    _ = @import("snp_gate.zig");
}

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

fn packet(frame: *[64]u8, sequence: u8) void {
    const header = [_]u8{ 0x52, 0x54, 0, 1, 2, 4, 0x52, 0x54, 0, 1, 2, 3, 0x88, 0xb5 };
    @memcpy(frame[0..header.len], &header);
    frame[14] = sequence;
}

fn submit(net: *Net, bytes: []u8, i: usize) !usize {
    const frame = bytes[page * i ..][0..64];
    packet(frame, @intCast(i + 1));
    try net.transmit(0, frame, null, null, null);
    return @intFromPtr(frame.ptr);
}

// The supervisor checks the live ring and caller pages before acknowledging
// each checkpoint. It enforces the deadline externally, even if EFI stalls.
fn waitForHost(ack: *volatile usize, step: usize) !usize {
    if (ack.* != step - 1) return error.EarlyAck;
    fixture.log("snp checkpoint={d}", .{step});
    while (ack.* == step - 1) std.atomic.spinLoopHint();
    return ack.*;
}

fn checkpoint(ack: *volatile usize, step: usize) !void {
    if (try waitForHost(ack, step) != step) return error.WrongAck;
}

fn challenge(g: *Gate, nets: [3]*Net, frame: []const u8, denied: *volatile usize) !void {
    for (nets) |net| {
        if (g.send(net, frame)) |_| return error.AdmittedLateSend else |err| {
            if (err != error.Closed) return err;
            denied.* += 1;
        }
    }
}

fn publish(g: *const Gate, records: *volatile [13]usize) void {
    for (g.sent, 0..) |address, i| records[i] = address;
    for (g.returned, 0..) |address, i| records[3 + i] = address;
    records[7] = g.polls;
    // Slot 8 belongs to the external supervisor, slot 11 counts denials.
    records[9] = g.count;
    records[10] = g.seen;
    records[12] = @intFromBool(g.phase == .balanced);
}

fn collectReturns(g: *Gate, nets: [3]*Net, scenario: fixture.Scenario) !void {
    // The negative controls deliberately act outside the shared owner.
    if (scenario == .snp_stolen and try receiveBuffer(nets[1]) != base) return error.WrongStolenBuffer;
    try g.poll(nets[2]);
    if (scenario == .snp_hidden and try receiveBuffer(nets[1]) != base + page) return error.WrongHiddenBuffer;
    try g.poll(nets[0]);
    if (g.phase == .sealed) try g.poll(nets[1]);
}

fn cooperative(nets: [3]*Net, bytes: []u8, scenario: fixture.Scenario) !void {
    const records: *volatile [13]usize = @ptrFromInt(base + 2 * page);
    const outside = scenario == .snp_outside or scenario == .snp_hidden;
    var g: Gate = .{};
    packet(bytes[0..64], 1);
    packet(bytes[page..][0..64], 2);
    packet(bytes[128..192], 3);
    try g.send(nets[0], bytes[0..64]);
    if (!outside) try g.send(nets[1], bytes[page..][0..64]);
    try g.seal();
    try challenge(&g, nets, bytes[128..192], &records[11]);
    publish(&g, records);
    try checkpoint(&records[8], 1);

    if (outside) try nets[1].transmit(0, bytes[page..][0..64], null, null, null);
    const result = if (collectReturns(&g, nets, scenario)) |_| "balanced" else |err| switch (err) {
        error.MissingReturn, error.UnknownReturn => @errorName(err),
        else => return err,
    };
    try challenge(&g, nets, bytes[128..192], &records[11]);
    publish(&g, records);
    const witnessed = switch (try waitForHost(&records[8], 2)) {
        2 => true,
        3 => false,
        else => return error.WrongAck,
    };
    fixture.log("snp closed=1 denied={d} sent={d} matched={d} local={s} quiet={d} pinned=3", .{
        records[11], g.count, @popCount(g.seen), result, @intFromBool(witnessed),
    });
    g.finish(witnessed) catch |err| {
        fixture.log("refused {s}", .{if (err == error.WrongPhase) result else @errorName(err)});
        fixture.halt();
    };
    if (scenario != .snp_guarded) return error.UnexpectedRelease;
}

fn lateSubmission(nets: [3]*Net, bytes: []u8, collect: bool) !void {
    const records: *volatile [9]usize = @ptrFromInt(base + 2 * page);
    var producer: [2]usize = undefined;
    var receipts: [4]usize = undefined;
    producer[0] = try submit(nets[0], bytes, 0);
    records[0] = producer[0];
    receipts[0] = try receiveBuffer(nets[2]);
    receipts[1] = try receiveBuffer(nets[2]);
    try reconcile(producer[0..1], receipts[0..2]);
    records[2] = receipts[0];
    records[3] = receipts[1];
    records[6] = 1;
    records[7] = 2;
    try checkpoint(&records[8], 1);

    // A different alias is still allowed to submit after that empty poll.
    // Keep the two poll intervals separate. Never discard the first zero.
    producer[1] = try submit(nets[1], bytes, 1);
    records[1] = producer[1];
    records[6] = 2;
    if (collect) {
        receipts[2] = try receiveBuffer(nets[2]);
        receipts[3] = try receiveBuffer(nets[2]);
        try reconcile(producer[1..], receipts[2..]);
        records[4] = receipts[2];
        records[5] = receipts[3];
        records[7] = 4;
    }
    try checkpoint(&records[8], 2);
    fixture.log("snp late=1 collected={d} pinned=3", .{@intFromBool(collect)});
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
    // The caller raised TPL before connecting to exclude normal callbacks.
    if (try receiveBuffer(nets[2]) != 0) return error.PriorReturn;
    const guarded = switch (scenario) {
        .snp_guarded, .snp_stolen, .snp_outside, .snp_hidden => true,
        else => false,
    };
    if (guarded or scenario == .snp_late or scenario == .snp_collected or scenario.exits()) {
        if (guarded) try cooperative(nets, bytes, scenario) else try lateSubmission(nets, bytes, scenario == .snp_collected or scenario == .exit_returned);
        for (handles) |h| try bs.closeProtocol(h, Net, efi.handle, null);
        return;
    }
    const records: *volatile [8]usize = @ptrFromInt(base + 2 * page);
    var submitted: [2]usize = undefined;
    for (0..2) |i| {
        submitted[i] = try submit(nets[i], bytes, i);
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
