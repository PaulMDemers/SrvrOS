// Freestanding KVM-only test, no physical boot path.
const efi = @import("std").os.uefi;
extern fn kvm_guest() c_int;
extern fn prepare_walk([*]const u8, usize, usize) c_int;
extern fn after_exit() c_int;

fn end(n: u32) noreturn {
    asm volatile ("outl %[n], $0xf4"
        :
        : [n] "{eax}" (n),
    );
    while (true) asm volatile ("cli; hlt");
}
var buffer: [256 * 1024]u8 align(8) = undefined;
pub fn main() efi.Status {
    if (kvm_guest() != 1) return .unsupported;
    const bs = efi.system_table.boot_services orelse end(2);
    const map = bs.getMemoryMap(&buffer) catch end(3);
    if (map.info.descriptor_version != 1 or prepare_walk(map.ptr, map.info.len, map.info.descriptor_size) != 1) end(4);
    if (bs._exitBootServices(efi.handle, map.info.key) != .success) end(5);
    asm volatile ("cli" ::: .{ .memory = true });
    const result = after_exit();
    end(if (result == 0) 0x21 else 6 + @as(u32, @intCast(result)));
}
