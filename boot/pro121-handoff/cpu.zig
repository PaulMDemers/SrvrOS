// This separate EFI entry must reject foreign topology before starting
// Limine, which processes MP requests before the kernel gets control.
const observer = @import("observer.zig");
const efi = @import("std").os.uefi;

fn leaf(n: u32, index: u32) [4]u32 {
    var a: u32 = undefined;
    var b: u32 = undefined;
    var c: u32 = undefined;
    var d: u32 = undefined;
    asm volatile ("cpuid"
        : [_] "={eax}" (a),
          [_] "={ebx}" (b),
          [_] "={ecx}" (c),
          [_] "={edx}" (d),
        : [_] "{eax}" (n),
          [_] "{ecx}" (index),
        : .{ .memory = true });
    return .{ a, b, c, d };
}

fn topology(root: [4]u32, cpu: [4]u32, smt: [4]u32, package: [4]u32) bool {
    const equal = @import("std").meta.eql;
    return root[0] >= 11 and root[1] == 0x756e6547 and root[2] == 0x6c65746e and root[3] == 0x49656e69 and
        cpu[0] == 0x306d4 and cpu[1] >> 24 == 0 and cpu[2] >> 31 == 0 and (cpu[3] & 0x220) == 0x220 and
        equal(smt, [4]u32{ 1, 2, 256, 0 }) and equal(package, [4]u32{ 4, 4, 513, 0 });
}

pub fn main() efi.Status {
    if (!topology(leaf(0, 0), leaf(1, 0), leaf(11, 0), leaf(11, 1))) return .unsupported;
    // Native observer separately checks the exact board's graphics identity,
    // CPU signature and boot correlation before starting the sibling loader.
    return observer.main();
}

test "boot CPU, threads and package must match before child launch" {
    const expect = @import("std").testing.expect;
    const root = [4]u32{ 20, 0x756e6547, 0x6c65746e, 0x49656e69 };
    const cpu = [4]u32{ 0x306d4, 1050624, 0, 0x220 };
    const pair = [4]u32{ 1, 2, 256, 0 };
    const pkg = [4]u32{ 4, 4, 513, 0 };
    try expect(topology(root, cpu, pair, pkg));
    try expect(!topology(root, cpu, pkg, pair));
    for ([_]u32{ 1, 2, 3 }) |i| {
        var wrong = cpu;
        wrong[1] |= i << 24;
        try expect(!topology(root, wrong, pair, pkg));
    }
    var vm = cpu;
    vm[2] = 1 << 31;
    try expect(!topology(root, vm, pair, pkg));
}
