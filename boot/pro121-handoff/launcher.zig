fn loaderPath(volume: *const efi.protocol.DevicePath, storage: *[512]u8, child: []const u16) !*const efi.protocol.DevicePath {
    const file_size = 4 + 2 * (child.len + 1);
    if (file_size > storage.len - 4) return error.BadDevicePath;
    const source: [*]const u8 = @ptrCast(volume);
    var offset: usize = 0;
    while (offset + 4 <= storage.len - file_size) {
        const node = source + offset;
        const size = std.mem.readInt(u16, node[2..4], .little);
        if (size < 4 or offset + size > storage.len - file_size) break;
        if (node[0] == 0x7f) {
            if (node[1] != 0xff or size != 4) break;
            @memcpy(storage[0..offset], source[0..offset]);
            const file = storage[offset..][0..file_size];
            file[0..2].* = .{ 4, 4 }; // Media, file path.
            std.mem.writeInt(u16, file[2..4], @intCast(file_size), .little);
            @memcpy(file[4..][0 .. child.len * 2], std.mem.sliceAsBytes(child[0..child.len]));
            file[file_size - 2 ..][0..2].* = .{ 0, 0 };
            storage[offset + file_size ..][0..4].* = .{ 0x7f, 0xff, 4, 0 };
            return @ptrCast(storage);
        }
        offset += size;
    }
    return error.BadDevicePath;
}

const std = @import("std");
const efi = std.os.uefi;
const finish = @import("child.zig").finish;
fn launch() !void {
    const bs = efi.system_table.boot_services orelse return error.NoServices;
    const image = (try bs.openProtocol(efi.protocol.LoadedImage, efi.handle, .{ .get_protocol = .{} })) orelse return error.NoImage;
    const volume = (try bs.openProtocol(efi.protocol.DevicePath, image.device_handle.?, .{ .get_protocol = .{} })) orelse return error.NoVolume;
    var buf: [512]u8 align(8) = undefined;
    @import("child.zig").trace("started\n");
    const native = try bs.loadImage(false, efi.handle, .{ .device_path = try loaderPath(volume, &buf, std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\BOOT\\NATIVE.EFI")) });
    if (bs._startImage(native, null, null) != .unsupported) return error.ForeignAccepted;
    @import("child.zig").trace("foreign refused\n");
    const vector = try bs.loadImage(false, efi.handle, .{ .device_path = try loaderPath(volume, &buf, std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\srvros\\0000000000000001\\loader\\PROBOOT.EFI")) });
    _ = bs._startImage(vector, null, null);
    return error.VectorReturned;
}
pub fn main() efi.Status {
    launch() catch |err| finish(@errorName(err));
    finish("unexpected");
}
