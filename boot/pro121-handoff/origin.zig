// Only the GRUB-facing image calls Exit with a photo message. An embedded
// observer returns normally on refusal, leaving GRUB's Exit handler intact.
const std = @import("std");
const efi = std.os.uefi;
const obs = @import("observer.zig");
const media = @import("storage_clients.zig");
const relay = @import("agent_relay.zig");
const hold = @import("agent_hold.zig");
const Loaded = efi.protocol.LoadedImage;
const Handle = efi.Handle;
const Services = efi.tables.BootServices;

const marker = 0x313231504f524947;
pub const Channel = extern struct {
    magic: u64 = marker,
    launcher: Handle,
    child: Handle,
    device: Handle,
    release: u64,
    length: u32 = 0,
    text: [240]u8 = @splat(0),

    pub fn validate(self: *const Channel, parent: Handle, child: Handle, device: Handle, release: u64) !void {
        if (self.magic != marker or self.launcher != parent or self.child != child or parent == child or
            device == parent or device == child or self.device != device or release == 0 or self.release != release) return error.ImageIdentity;
    }

    pub fn reply(self: *const Channel) ![]const u8 {
        if (self.length == 0 or self.length >= self.text.len) return error.NoReason;
        const bytes = self.text[0..self.length];
        if (!std.mem.startsWith(u8, bytes, "PRO STOP ")) return error.InvalidReason;
        for (bytes) |c| if ((c < ' ' and c != '\r' and c != '\n') or c > 126) return error.InvalidReason;
        return bytes;
    }
};

pub fn loaded(bs: *Services, h: Handle) !*Loaded {
    return (try bs.openProtocol(Loaded, h, .{ .get_protocol = .{} })) orelse error.NoImage;
}

fn contains(base: usize, size: u64, p: usize, len: usize) bool {
    return base != 0 and size <= std.math.maxInt(usize) - base and p >= base and len <= size and p - base <= size - len;
}

pub fn binding(image: *const Loaded, parent: Handle) !void {
    const actual: *const ?Handle = @ptrCast(&image.parent_handle);
    const file: *const ?*efi.protocol.DevicePath = @ptrCast(&image.file_path);
    if (actual.* != parent or image.device_handle != null or image.system_table != efi.system_table or file.* != null) return error.ImageBinding;
}

pub fn imageRelease(image: *const Loaded) !u64 {
    const file: *const ?*efi.protocol.DevicePath = @ptrCast(&image.file_path);
    return obs.releaseOf(file.* orelse return error.MissingPath);
}

// Use only the validated launcher's release for the sibling Limine lookup.
// The firmware-loaded observer has no disk path of its own.
var source: ?Handle = null;
var expected_release: u64 = 0;
pub fn launcherImage(bs: *Services) !*Loaded {
    const parent = source orelse return error.NoParent;
    try binding(try loaded(bs, efi.handle), parent);
    const image = try loaded(bs, parent);
    if (media.parent != parent or image.device_handle != relay.agents.boot_device or
        try imageRelease(image) != expected_release) return error.ImageBinding;
    return image;
}

fn enter(bs: *Services) !*Channel {
    const image = try loaded(bs, efi.handle);
    const parent_ptr: *const ?Handle = @ptrCast(&image.parent_handle);
    const parent = parent_ptr.* orelse return error.NoParent;
    if (parent == efi.handle) return error.ReusedHandle;
    const outer = try loaded(bs, parent);
    const device = outer.device_handle orelse return error.NoDevice;
    const file: *const ?*efi.protocol.DevicePath = @ptrCast(&outer.file_path);
    const release = try obs.releaseOf(file.* orelse return error.MissingPath);
    try binding(image, parent);
    if (!contains(@intFromPtr(image.image_base), image.image_size, @intFromPtr(&enter), 1)) return error.ImageExtent;
    const data = image.load_options orelse return error.NoChannel;
    if (image.load_options_size != @sizeOf(Channel) or @intFromPtr(data) % @alignOf(Channel) != 0 or
        !contains(@intFromPtr(outer.image_base), outer.image_size, @intFromPtr(data), @sizeOf(Channel))) return error.ChannelExtent;
    const channel: *Channel = @ptrCast(@alignCast(data));
    try channel.validate(parent, efi.handle, device, release);
    if (channel.length != 0 or !std.mem.allEqual(u8, &channel.text, 0)) return error.DirtyChannel;
    source = parent;
    expected_release = release;
    relay.agents.boot_device = device;
    media.parent = parent;
    media.image_contains_code = true;
    return channel;
}

pub fn run(comptime survey: fn () anyerror!efi.Status) efi.Status {
    const ch = enter(efi.system_table.boot_services orelse return .aborted) catch return .aborted;
    _ = survey() catch |err| {
        if (err == error.CleanupFailed or err == error.ReleaseFailed) hold.reportRefusal(err);
        ch.length = @intCast(relay.refusalText(err, &ch.text).len);
        return .aborted;
    };
    ch.length = @intCast(relay.refusalText(error.ChildReturned, &ch.text).len);
    return .aborted;
}

test "observer identity requires distinct handles, exact device, release and bounded reply" {
    const a: Handle = @ptrFromInt(0x1000);
    const b: Handle = @ptrFromInt(0x2000);
    const d: Handle = @ptrFromInt(0x3000);
    var c = Channel{ .launcher = a, .child = b, .device = d, .release = 1 };
    try c.validate(a, b, d, 1);
    const reject = std.testing.expectError;
    try reject(error.ImageIdentity, c.validate(a, a, d, 1));
    try reject(error.ImageIdentity, c.validate(a, b, a, 1));
    try reject(error.ImageIdentity, c.validate(b, a, d, 1));
    try reject(error.ImageIdentity, c.validate(a, b, d, 2));
    try reject(error.NoReason, c.reply());
    c.length = 240;
    try reject(error.NoReason, c.reply());
    c.length = 10;
    try reject(error.InvalidReason, c.reply());
    @memcpy(c.text[0..10], "PRO STOP X");
    try std.testing.expectEqualStrings("PRO STOP X", try c.reply());
    c.text[9] = 0;
    try reject(error.InvalidReason, c.reply());
    try std.testing.expect(contains(32, 64, 64, 32));
    try std.testing.expect(!contains(32, 64, 64, 33));
    try std.testing.expect(!contains(32, 64, 31, 1));
    try std.testing.expect(!contains(32, std.math.maxInt(usize), 33, 1));
}
