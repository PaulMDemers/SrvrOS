// Diagnostics only, after the ordered comparison has already failed.
// Match full tuples, including duplicate occurrences. No handle leaves EFI.
const std = @import("std");
const efi = std.os.uefi;
const Entry = efi.tables.ProtocolInformationEntry;
const Category = enum { order, added, removed, agent, controller, mode, opens, multiple };
const Diff = struct {
    kind: Category,
    minus: usize,
    plus: usize,
    old: ?Entry,
    new: ?Entry,
    self_before: usize,
    self_after: usize,
    management: bool,
};
fn manages(e: Entry) bool {
    return @intFromEnum(e.attributes) & 56 != 0;
}
fn classify(a: []const Entry, b: []const Entry, me: efi.Handle) Diff {
    var used = [_]bool{false} ** 128;
    var d = Diff{ .kind = .order, .minus = 0, .plus = 0, .old = null, .new = null, .self_before = 0, .self_after = 0, .management = false };
    for (a) |e| {
        if (e.agent_handle == me) d.self_before += 1;
        for (b, 0..) |v, i| {
            if (!used[i] and std.meta.eql(e, v)) {
                used[i] = true;
                break;
            }
        } else {
            if (d.old == null) d.old = e;
            d.minus += 1;
            d.management = d.management or manages(e);
        }
    }
    for (b, 0..) |v, i| {
        if (v.agent_handle == me) d.self_after += 1;
        if (used[i]) continue;
        if (d.new == null) d.new = v;
        d.plus += 1;
        d.management = d.management or manages(v);
    }
    if (d.minus == 0 and d.plus == 0) return d;
    if (d.minus == 0) d.kind = .added else if (d.plus == 0) d.kind = .removed else if (d.minus == 1 and d.plus == 1) {
        const old = d.old.?;
        const new = d.new.?;
        const changes = [_]bool{ old.agent_handle != new.agent_handle, old.controller_handle != new.controller_handle, old.attributes != new.attributes, old.open_count != new.open_count };
        const kinds = [_]Category{ .agent, .controller, .mode, .opens };
        for (changes, kinds) |changed, kind| {
            if (!changed) continue;
            if (d.kind != .order) {
                d.kind = .multiple;
                break;
            }
            d.kind = kind;
        }
    } else d.kind = .multiple;
    return d;
}
fn mode(e: ?Entry) u32 {
    return if (e) |x| @intFromEnum(x.attributes) else 0;
}
fn opens(e: ?Entry) u32 {
    return if (e) |x| x.open_count else 0;
}

pub fn describe(buf: []u8, a: []const Entry, b: []const Entry, me: efi.Handle, inspection: []const u8) []const u8 {
    if (a.len > 128 or b.len > 128) return "";
    const d = classify(a, b, me);
    return std.fmt.bufPrint(buf, "GOP {s} inspect={s} records={d}->{d} self={d}->{d}\r\nremoved={d} added={d} manager={d} first mode={d}->{d} opens={d}->{d}", .{ @tagName(d.kind), inspection, a.len, b.len, d.self_before, d.self_after, d.minus, d.plus, @intFromBool(d.management), mode(d.old), mode(d.new), opens(d.old), opens(d.new) }) catch "";
}

test "ordered drift diagnostics preserve multiplicity and identify changes without addresses" {
    const me: efi.Handle = @ptrFromInt(0x11110000);
    const owner: efi.Handle = @ptrFromInt(0x22220000);
    const x = Entry{ .agent_handle = owner, .controller_handle = null, .attributes = .by_driver, .open_count = 1 };
    const y = Entry{ .agent_handle = me, .controller_handle = null, .attributes = .get_protocol, .open_count = 1 };
    const order = classify(&.{ x, y, x }, &.{ y, x, x }, me);
    try std.testing.expect(order.kind == .order and !order.management);
    const dupe = classify(&.{ x, y, x }, &.{ y, x, y }, me);
    try std.testing.expect(dupe.kind == .multiple and dupe.management and dupe.plus == 1 and dupe.minus == 1);
    try std.testing.expect(classify(&.{x}, &.{}, me).kind == .removed);
    const added = classify(&.{x}, &.{ x, y }, me);
    try std.testing.expect(added.kind == .added and added.self_before == 0 and added.self_after == 1 and !added.management);
    var v = x;
    v.open_count = 2;
    try std.testing.expect(classify(&.{x}, &.{v}, me).kind == .opens);
    v = x;
    v.controller_handle = owner;
    try std.testing.expect(classify(&.{x}, &.{v}, me).kind == .controller);
    v = x;
    v.agent_handle = me;
    try std.testing.expect(classify(&.{x}, &.{v}, me).kind == .agent);
    v = x;
    v.attributes = .exclusive;
    try std.testing.expect(classify(&.{x}, &.{v}, me).kind == .mode);
    var buf: [160]u8 = undefined;
    const full = [_]Entry{x} ** 128;
    const msg = describe(&buf, &full, &.{y}, me, "ok");
    try std.testing.expect(std.mem.indexOf(u8, msg, "removed=128 added=1 manager=1") != null);
    try std.testing.expect(std.mem.indexOf(u8, msg, "0x") == null);
}
