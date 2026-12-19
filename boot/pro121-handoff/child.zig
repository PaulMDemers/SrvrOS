// VM-only post-exit reader, never shipped as a loader.
const std = @import("std");
const efi = std.os.uefi;
const obs = @import("observer.zig");
const Model = @import("fixture.zig").Model;
var buffer: [131072]u8 align(8) = undefined;
pub fn trace(msg: []const u8) void {
    for (msg) |b| asm volatile ("outb %[b], %[port]"
        :
        : [b] "{al}" (b),
          [port] "{dx}" (@as(u16, 0xe9)),
    );
}
pub fn finish(msg: []const u8) noreturn {
    trace(msg);
    asm volatile ("outl %[b], %[port]"
        :
        : [b] "{eax}" (@as(u32, 0x10)),
          [port] "{dx}" (@as(u16, 0xf4)),
    );
    while (true) asm volatile ("hlt");
}
fn check() !void {
    trace("child\n");
    const st = efi.system_table;
    const bs = st.boot_services orelse return error.NoServices;
    const map = try bs.getMemoryMap(&buffer);
    if (obs.transferred(st, map)) |_| return error.Premature else |err| if (err != error.BadExit) return err;
    if (bs._exitBootServices(efi.handle, map.info.key) != .success) return error.Exit;
    trace("exit\n");
    const p = try obs.transferred(st, map);
    var bad = st.*;
    bad.hdr.crc32 ^= 1;
    if (obs.transferred(&bad, map)) |_| return error.CrcAccepted else |err| if (err != error.TableCrc) return err;
    var empty = map;
    empty.info.len = 0;
    if (obs.transferred(st, empty)) |_| return error.MapAccepted else |err| if (err != error.BadMap) return err;
    const live = try obs.survey(&Model.device, @intFromPtr(p));
    if (!obs.consistent(p, 1, p.initial.nonce, true, Model.cpu().?, live)) return error.Refused;
    if (obs.consistent(p, 1, p.initial.nonce, false, Model.cpu().?, live)) return error.Mixed;
}
pub fn main() efi.Status {
    check() catch |err| finish(@errorName(err));
    finish("PRO121 EFI exit verified synthetic=1 grants=0\n");
}
