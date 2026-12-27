// Q35 fixture only. Mark notification in unused NVS space. Neither this
// event nor its registration touches the remapper or alters the loader.
const std = @import("std");
const efi = std.os.uefi;
pub const main = @import("loader").main;
pub const observeBeforeLoader = @import("preloader.zig").observeBeforeLoader;

fn notify(_: efi.Event, ctx: ?*anyopaque) callconv(efi.cc) void {
    const count: *volatile u64 = @ptrCast(@alignCast(ctx.?));
    count.* +%= 1;
}

pub fn markExit(bs: *efi.tables.BootServices, child: efi.Handle, root: u64) !efi.Event {
    const image = (try bs.openProtocol(efi.protocol.LoadedImage, child, .{ .get_protocol = .{} })) orelse return error.NoImage;
    const base = @intFromPtr(image.image_base);
    if (base % 4096 != 0) return error.BadLoader;
    if (@hasDecl(@import("root"), "source_loader")) {
        if (image.image_size < 0x40000 or image.image_size > 0x60000) return error.BadLoader;
    } else if (image.image_size != 0x4e000) return error.BadLoader;
    const count: *u64 = @ptrFromInt(root + @import("peer_root").arena_pages * 4096 + 2144);
    count.* = 0;
    var line: [128]u8 = undefined;
    const bytes = try std.fmt.bufPrint(&line, "q35-marker loader={x} notify={x} exit={x}\n", .{ base, @intFromPtr(&notify), @intFromPtr(bs._exitBootServices) });
    var event: efi.Event = undefined;
    if (bs._createEvent(@bitCast(efi.EventType.signal_exit_boot_services), .notify, notify, count, &event) != .success)
        return error.NoEvent;
    for (bytes) |value| asm volatile ("outb %[value], %[port]"
        :
        : [value] "{al}" (value),
          [port] "{dx}" (@as(u16, 0xe9)),
    );
    return event;
}
