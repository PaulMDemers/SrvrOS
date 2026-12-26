// Dedicated two-call GRUB diagnostic. No EFI text output on the normal
// path: the firmware console may be invisible after GRUB starts a child.
const std = @import("std");
const efi = std.os.uefi;
const hold = @import("agent_hold.zig");
const observer = @import("observer.zig");
const progress = @import("provider_progress.zig");
pub const agents = @import("agents.zig");
pub const provider_survey = true;
pub const hold_failure = true;
pub const grub_report = true;
pub const wake_survey = true;

const Mode = enum { entry, survey };
fn parse(raw: []const u8) !Mode {
    const probe = std.unicode.utf8ToUtf16LeStringLiteral("pro121-entry");
    const survey = std.unicode.utf8ToUtf16LeStringLiteral("pro121-survey");
    if (std.mem.eql(u8, raw, std.mem.asBytes(probe))) return .entry;
    if (std.mem.eql(u8, raw, std.mem.asBytes(survey))) return .survey;
    return error.BadInvocation;
}

fn invocation(bs: *efi.tables.BootServices) !Mode {
    const image = (try bs.openProtocol(efi.protocol.LoadedImage, efi.handle, .{ .get_protocol = .{ .agent = efi.handle } })) orelse return error.NoImage;
    const mode: anyerror!Mode = if (image.load_options) |p|
        if (image.load_options_size <= 64)
            parse(@as([*]const u8, @ptrCast(p))[0..image.load_options_size])
        else
            error.BadInvocation
    else
        error.BadInvocation;
    if (@hasDecl(@import("root"), "wake_survey")) {
        agents.boot_device = image.device_handle;
        const media = @import("storage_clients.zig");
        const parent: *const ?efi.Handle = @ptrCast(&image.parent_handle);
        media.parent = parent.*;
        const base = @intFromPtr(image.image_base);
        const pc = @intFromPtr(&invocation);
        media.image_contains_code = pc >= base and pc - base < image.image_size;
    }
    bs.closeProtocol(efi.handle, efi.protocol.LoadedImage, efi.handle, null) catch return error.ReleaseFailed;
    return mode;
}

pub fn main() efi.Status {
    return dispatch(observer.main);
}

pub fn dispatch(comptime survey: fn () efi.Status) efi.Status {
    const bs = efi.system_table.boot_services orelse return .aborted;
    const mode = invocation(bs) catch |err| reportRefusal(err);
    // A fresh image is loaded for the survey. Never carry a handle,
    // mapping, entry result or permission across the two invocations.
    if (mode == .entry) return .success;
    return survey();
}

pub fn reportRefusal(err: anyerror) noreturn {
    // Never unload with potentially live callbacks or unreleased opens.
    if (err == error.CleanupFailed or err == error.ReleaseFailed) hold.reportRefusal(err);
    var buf: [240]u8 = undefined;
    exitText(err, refusalText(err, &buf));
}

pub fn refusalText(err: anyerror, buf: *[240]u8) []const u8 {
    if (@hasDecl(@import("root"), "beforeLimine") and err == error.MeasurementOnly) {
        const reply = @import("root").measurement;
        if (reply.len == 0 or reply.len >= buf.len) hold.reportRefusal(err);
        @memcpy(buf[0..reply.len], reply);
        return buf[0..reply.len];
    }
    return if ((err == error.UnexpectedClient or err == error.PathDrift or err == error.BootPathDrift) and agents.media_detail.len != 0)
        std.fmt.bufPrint(buf, "PRO STOP 05e / {s}\r\n{s}", .{ @errorName(err), agents.media_detail }) catch hold.reportRefusal(err)
    else if (err == error.Drift and agents.routes.difference.len != 0)
        std.fmt.bufPrint(buf, "PRO STOP {s} / Drift\r\n{s}", .{ progress.last, agents.routes.difference }) catch hold.reportRefusal(err)
    else
        std.fmt.bufPrint(buf, "PRO STOP {s} / {s} / {s}", .{ progress.last, agents.routes.step, @errorName(err) }) catch hold.reportRefusal(err);
}

pub fn exitText(err: anyerror, text: []const u8) noreturn {
    const bs = efi.system_table.boot_services orelse hold.reportRefusal(err);
    // ExitData is a null-terminated UTF-16 string measured in bytes.
    const bytes = bs.allocatePool(.loader_data, 2 * (text.len + 1)) catch hold.reportRefusal(err);
    for (text, 0..) |b, i| {
        bytes[2 * i] = b;
        bytes[2 * i + 1] = 0;
    }
    @memset(bytes[2 * text.len ..], 0);
    // The caller is the photo-stop GRUB menu. No timed fallback.
    bs.exitWithData(efi.handle, .aborted, bytes) catch {};
    bs.freePool(bytes.ptr) catch {};
    hold.reportRefusal(err);
}

test "entry and survey require distinct complete UTF-16 arguments" {
    const entry = std.mem.asBytes(std.unicode.utf8ToUtf16LeStringLiteral("pro121-entry"));
    const survey = std.mem.asBytes(std.unicode.utf8ToUtf16LeStringLiteral("pro121-survey"));
    try std.testing.expectEqual(Mode.entry, try parse(entry));
    try std.testing.expectEqual(Mode.survey, try parse(survey));
    try std.testing.expectError(error.BadInvocation, parse(""));
    try std.testing.expectError(error.BadInvocation, parse(survey[0 .. survey.len - 2]));
    try std.testing.expectError(error.BadInvocation, parse(entry ++ survey));
}

test {
    _ = @import("gop_difference.zig");
}
