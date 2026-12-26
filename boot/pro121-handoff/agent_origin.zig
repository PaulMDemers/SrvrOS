// GRUB's PE loader can lend us its own image handle. The observer
// needs an independent firmware handle. No extra file access or
// replacement of firmware services is required.
const std = @import("std");
const efi = std.os.uefi;
const Services = efi.tables.BootServices;
const Handle = efi.Handle;
const relay = @import("agent_relay.zig");
const origin = @import("origin.zig");
const media = @import("storage_clients.zig");
const hold = @import("agent_hold.zig");
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;

var channel: origin.Channel = undefined;
const payload = @embedFile("payload");

fn prepare(bs: *Services, image: Handle, device: Handle, release: u64) !void {
    const info = try origin.loaded(bs, image);
    try origin.binding(info, efi.handle);
    if (info.load_options != null or info.load_options_size != 0) return error.ExistingOptions;
    try media.checkPaths(bs, relay.agents.get, false);
    try relay.agents.recheckInventory(bs);
    channel = .{ .launcher = efi.handle, .child = image, .device = device, .release = release };
    info.load_options = @ptrCast(&channel);
    info.load_options_size = @sizeOf(origin.Channel);
}

fn launch(bs: *Services) ![]const u8 {
    const device = relay.agents.boot_device orelse return error.NoDevice;
    try relay.agents.beginMedia(bs);
    const release = try origin.imageRelease(try origin.loaded(bs, efi.handle));
    // Supplying a path also asks firmware to locate a filesystem,
    // changing the open lists on OVMF. This image lives only in RAM.
    var child: ?Handle = null;
    const load: *const fn (bool, Handle, ?*const efi.protocol.DevicePath, ?[*]const u8, usize, *?Handle) callconv(efi.cc) efi.Status = @ptrCast(bs._loadImage);
    const status = load(false, efi.handle, null, payload.ptr, payload.len, &child);
    const h = child orelse return error.ObserverLoad;
    if (h == efi.handle or h == device) return error.ReusedHandle;
    if (status != .success) {
        if (status == .security_violation and bs._unloadImage(h) != .success) return error.CleanupFailed;
        return error.ObserverLoad;
    }
    prepare(bs, h, device, release) catch |err| {
        if (bs._unloadImage(h) != .success) return error.CleanupFailed;
        return err;
    };
    // StartImage releases a returning EFI application. Its image fields
    // and handles must not be dereferenced after the call.
    const result = bs._startImage(h, null, null);
    if (result != .aborted) return error.ObserverReturned;
    try channel.validate(efi.handle, h, device, release);
    return channel.reply();
}

fn survey() efi.Status {
    const bs = efi.system_table.boot_services orelse return .aborted;
    const original = bs._exit;
    const outcome = launch(bs);
    // Never call a changed exit callback. A normal return goes to the
    // same GRUB photo hold even when details cannot be delivered.
    if (bs._exit != original) {
        _ = outcome catch |err| {
            if (err == error.CleanupFailed or err == error.ReleaseFailed) hold.reportRefusal(err);
            return .aborted;
        };
        return .aborted;
    }
    const reason = outcome catch |err| relay.reportRefusal(err);
    relay.exitText(error.ObserverReturned, reason);
}
pub fn main() efi.Status {
    return relay.dispatch(survey);
}
