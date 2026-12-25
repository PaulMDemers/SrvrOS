// Disposable, single-CPU EFI fixture only. All cooperating aliases share
// this object at callback TPL. No claim about other firmware or CPUs.
const std = @import("std");
const Net = std.os.uefi.protocol.SimpleNetwork;

pub const Gate = struct {
    const Phase = enum { open, sealed, balanced, failed, finished };
    phase: Phase = .open,
    busy: bool = false,
    // Two actual packets and room for a third. A rejected late call must
    // fail on the cutoff itself, even if the caller has spare capacity.
    sent: [3]usize = @splat(0),
    count: usize = 0,
    returned: [4]usize = @splat(0),
    polls: usize = 0,
    seen: u8 = 0,

    pub fn send(self: *Gate, net: anytype, frame: []const u8) !void {
        if (self.phase != .open) return error.Closed;
        if (self.busy) return error.Busy;
        const address = @intFromPtr(frame.ptr);
        if (frame.len != 64 or address == 0 or self.count == self.sent.len) return error.InvalidSubmission;
        for (self.sent[0..self.count]) |old| {
            if (@max(old, address) - @min(old, address) < frame.len) return error.InvalidSubmission;
        }
        self.busy = true;
        defer self.busy = false;
        // Preserve even an uncertain address on an EFI error. Never retry.
        self.sent[self.count] = address;
        errdefer self.phase = .failed;
        try net.transmit(0, frame, null, null, null);
        self.count += 1;
    }

    pub fn seal(self: *Gate) !void {
        if (self.phase != .open) return error.Closed;
        self.phase = .sealed;
        // An admitted call may still be inside EFI. Close admission now.
        // poll() must wait until its result has been recorded.
    }

    // Exactly one consumer at a time. Match by address across all aliases.
    // A premature empty result is a refusal for this bounded experiment.
    pub fn poll(self: *Gate, net: anytype) !void {
        if (self.busy) return error.Busy;
        if (self.phase != .sealed) return error.WrongPhase;
        self.busy = true;
        defer self.busy = false;
        errdefer self.phase = .failed;
        var ptr: ?[*]u8 = null;
        try net.getStatus(null, &ptr);
        const address = @intFromPtr(ptr);
        self.returned[self.polls] = address;
        self.polls += 1;
        if (address == 0) {
            if (self.count == 0 or self.polls != self.count + 1) return error.MissingReturn;
            self.phase = .balanced;
            return;
        }
        const slot = std.mem.indexOfScalar(usize, self.sent[0..self.count], address) orelse return error.UnknownReturn;
        const bit = @as(u8, 1) << @intCast(slot);
        if (self.seen & bit != 0) return error.DuplicateReturn;
        self.seen |= bit;
    }

    pub fn finish(self: *Gate, witnessed: bool) !void {
        if (self.busy) return error.Busy;
        if (self.phase != .balanced) return error.WrongPhase;
        self.phase = .finished;
        if (!witnessed) return error.UnrecordedTraffic;
    }
};

const Fake = struct {
    during: ?*Gate = null,
    fail: bool = false,
    calls: usize = 0,
    receipt: ?[*]u8 = null,

    fn transmit(self: *Fake, _: usize, frame: []const u8, _: ?*const Net.MacAddress, _: ?*const Net.MacAddress, _: ?*const u16) anyerror!void {
        self.calls += 1;
        if (self.during) |g| {
            try g.seal();
            try std.testing.expectError(error.Closed, g.send(self, frame));
            try std.testing.expectError(error.Busy, g.poll(self));
        }
        if (self.fail) return error.DeviceError;
    }

    fn getStatus(self: *Fake, _: ?*Net.InterruptStatus, ptr: *?[*]u8) !void {
        if (self.fail) return error.DeviceError;
        ptr.* = self.receipt;
    }
};

test "sealing during a send closes admission before the last result" {
    var g: Gate = .{};
    var n: Fake = .{ .during = &g };
    var frame: [64]u8 = @splat(0);
    try std.testing.expectError(error.WrongPhase, g.poll(&n));
    try g.send(&n, &frame);
    try std.testing.expectEqual(1, n.calls);
    n.receipt = &frame;
    try g.poll(&n);
    try std.testing.expectError(error.WrongPhase, g.finish(true));
    n.receipt = null;
    try g.poll(&n);
    try g.finish(true);
    try std.testing.expectError(error.WrongPhase, g.finish(true));
    try std.testing.expectError(error.Closed, g.send(&n, &frame));
}

test "address accounting accepts reverse order once and refuses a missing witness" {
    var g: Gate = .{};
    var n: Fake = .{};
    var frames: [2][64]u8 = undefined;
    for (&frames) |*f| try g.send(&n, f);
    try std.testing.expectError(error.InvalidSubmission, g.send(&n, &frames[1]));
    try g.seal();
    n.receipt = &frames[1];
    try g.poll(&n);
    n.receipt = &frames[0];
    try g.poll(&n);
    n.receipt = null;
    try g.poll(&n);
    try std.testing.expectEqual(3, g.seen);
    try std.testing.expectError(error.UnrecordedTraffic, g.finish(false));
    try std.testing.expectError(error.WrongPhase, g.finish(true));
}

test "uncertain calls, lost returns and foreign or repeated addresses fail closed" {
    var frames: [2][64]u8 = undefined;
    for (0..5) |i| {
        var g: Gate = .{};
        var n: Fake = .{ .fail = i == 0 };
        if (i == 0) {
            try std.testing.expectError(error.DeviceError, g.send(&n, &frames[0]));
            try std.testing.expectEqual(@intFromPtr(&frames[0]), g.sent[0]);
        } else {
            try g.send(&n, &frames[0]);
            try g.seal();
            n.fail = i == 1;
            n.receipt = switch (i) {
                3 => &frames[1],
                4 => &frames[0],
                else => null,
            };
            if (i == 4) try g.poll(&n);
            const errors = [_]anyerror{ error.DeviceError, error.DeviceError, error.MissingReturn, error.UnknownReturn, error.DuplicateReturn };
            try std.testing.expectError(errors[i], g.poll(&n));
        }
        try std.testing.expectError(error.WrongPhase, g.finish(true));
        try std.testing.expectError(error.WrongPhase, g.poll(&n));
        try std.testing.expectError(error.Closed, g.send(&n, &frames[1]));
    }
}

test "no overlapping buffer or slot reuse even at capacity" {
    var g: Gate = .{};
    var n: Fake = .{};
    var bytes: [256]u8 = undefined;
    try g.send(&n, bytes[64..128]);
    try std.testing.expectError(error.InvalidSubmission, g.send(&n, bytes[63..127]));
    try std.testing.expectError(error.InvalidSubmission, g.send(&n, bytes[127..191]));
    try g.send(&n, bytes[0..64]);
    try g.send(&n, bytes[128..192]);
    try std.testing.expectError(error.InvalidSubmission, g.send(&n, bytes[192..256]));
    try g.seal();
    for (0..3) |i| {
        n.receipt = @ptrFromInt(g.sent[i]);
        try g.poll(&n);
    }
    n.receipt = null;
    try g.poll(&n);
    try g.finish(true);
    try std.testing.expectEqual(3, n.calls);
}
