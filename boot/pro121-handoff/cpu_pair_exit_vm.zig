// Disposable Q35 only. Never linked with an installed loader.
const efi = @import("std").os.uefi;
extern fn kvm_guest() c_int;
extern fn pair_case() c_int;
extern fn install_pair([*]const u8, usize, usize, *anyopaque) c_int;
extern fn pair_notify() void;
extern fn observe_return() c_int;
extern fn restore_root() c_int;

fn notify(_: efi.Event, _: ?*anyopaque) callconv(efi.cc) void {
    pair_notify();
}

fn end(n: u32) noreturn {
    asm volatile ("outl %[n], $0xf4"
        :
        : [n] "{eax}" (n),
    );
    while (true) asm volatile ("cli; hlt");
}

var buffer: [256 * 1024]u8 align(8) = undefined;

pub fn main() efi.Status {
    if (kvm_guest() != 1 or pair_case() != 1) return .unsupported;
    const bs = efi.system_table.boot_services orelse end(2);
    const pages = bs.allocatePages(.{ .max_address = @ptrFromInt(0x1ffff000) }, .loader_data, 6) catch end(3);
    var event: efi.Event = undefined;
    if (bs._createEvent(@bitCast(efi.EventType.signal_exit_boot_services), .notify, notify, null, &event) != .success) end(4);
    const map = bs.getMemoryMap(&buffer) catch end(5);
    if (map.info.descriptor_version != 1) end(6);
    var result = install_pair(map.ptr, map.info.len, map.info.descriptor_size, pages.ptr);
    if (result == 0) {
        if (bs._exitBootServices(efi.handle, map.info.key) == .success) {
            asm volatile ("cli" ::: .{ .memory = true });
            result = observe_return();
        } else result = 7;
    }
    if (restore_root() != 1) end(8);
    end(if (result == 0) 0x21 else @intCast(result));
}
