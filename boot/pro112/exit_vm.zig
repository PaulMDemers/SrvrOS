// Disposable Q35/OVMF only. Leave the network drivers connected through
// ExitBootServices. No EFI calls, allocation or page recycling after exit.
const std = @import("std");
const efi = std.os.uefi;
const Services = efi.tables.BootServices;
const fixture = @import("release_vm.zig");
const hw = @import("active_vm.zig");
const rd = hw.rd;
const wr = hw.wr;
const load = hw.load;
const store = hw.store;
const page = hw.page;
const vtd = hw.vtd;
const root = 0x10003000;
const ack = root + 7 * page - 8; // Outside the peer's 128-byte descriptor ring.
var buffer: [131072]u8 align(8) = undefined;

fn command(rid: u8, before: u16, after: u16) !void {
    // Single CPU, IF clear. Leave the adjacent PCI status word untouched.
    const address = 0x80000004 | (@as(u32, rid) << 8);
    asm volatile ("outl %[v], %[p]"
        :
        : [v] "{eax}" (address),
          [p] "{dx}" (@as(u16, 0xcf8)),
    );
    if (readCommand() != before) return error.Command;
    asm volatile ("outw %[v], %[p]"
        :
        : [v] "{ax}" (after),
          [p] "{dx}" (@as(u16, 0xcfc)),
    );
    if (readCommand() != after) return error.Fence;
}

fn readCommand() u16 {
    return asm volatile ("inw %[p], %[v]"
        : [v] "={ax}" (-> u16),
        : [p] "{dx}" (@as(u16, 0xcfc)),
    );
}

fn isolate(scenario: fixture.Scenario) !void {
    for ([_]u8{ 0x28, 0x30, 0xfa }) |rid| try command(rid, 7, 0x403);
    hw.checkIommu() catch |err| {
        if (scenario != .exit_inherited or err != error.ForeignIommu or rd(vtd + 0x1c) != 0x41000000 or
            load(vtd + 0x20) != root + 4 * page or load(vtd + 0xb8) != root + 5 * page + 7) return err;
        fixture.log("refused inherited tables", .{});
        fixture.halt();
    };
    if (scenario == .exit_inherited) return error.MissingRefusal;
    const partial = scenario == .exit_partial;
    wr(vtd + 0xfc, if (partial) 0x90010000 else 0x90030000);
    const result = load(vtd + 0xf8);
    if (result != 0x1203000000000000) {
        if (!partial or result != 0x1201000000000000) return error.Drain;
        fixture.log("refused incomplete drain", .{});
        fixture.halt();
    }
    if (partial) return error.MissingRefusal;

    // The peer alone gets a context. No boot disk pass-through.
    const top = root + 2 * page;
    store(root, root + page + 1);
    store(root + page + 0x300, top + 1);
    store(root + page + 0x308, 0x202);
    store(top + 8, top + page + 3);
    store(top + page, top + 2 * page + 3);
    store(top + 2 * page, top + 3 * page + 3);
    store(top + 3 * page + 8, root + 6 * page + 3);
    store(top + 3 * page + 16, root + 7 * page + 1);
    store(root + 7 * page, 0x0102030405060709);
    try hw.enable(root);
    try command(0x30, 0x403, 0x407);
}

fn challenge(ring: u32, head: u32) !void {
    const b = hw.bars[0];
    const slot = (head + 15) % 16;
    if (rd(vtd + 0x34) != 0 or load(vtd + 0x228) != 0 or load(root + page + 0x280) != 0) return error.PriorFault;
    // Ask for the last real firmware descriptor under translation. Never
    // reconstruct its contents or give the target a mapping to any page.
    wr(b + 0x3800, ring);
    wr(b + 0x3804, 0);
    wr(b + 0x3808, 256);
    wr(b + 0x3810, slot);
    wr(b + 0x3818, head);
    try command(0x28, 0x403, 0x407);
    wr(b + 0x400, 0xa);
    wr(b + 0x400, 0);
    try command(0x28, 0x407, 0x403);
    if (rd(b + 0x3810) != head or rd(b + 0x3818) != head) return error.NoProgress;
    if (rd(vtd + 0x34) != 2 or load(vtd + 0x220) != (ring + 16 * slot) & 0xfffff000 or
        load(vtd + 0x228) != 0xc000000200000028) return error.WrongFault;
}

fn checkpoint(comptime marker: []const u8, step: u64) !void {
    fixture.log(marker, .{});
    while (load(ack) == step - 1) asm volatile ("pause");
    if (load(ack) != step) return error.Witness;
}

pub fn run(bs: *Services, scenario: fixture.Scenario, prior: Services.TaskPriorityLevel, target: efi.Handle, peer: efi.Handle) !void {
    try hw.identify(bs, target, 0);
    try hw.identify(bs, peer, 1);
    const b = hw.bars[0];
    const ring = rd(b + 0x3800);
    const head = rd(b + 0x3810);
    if (rd(b + 0x3804) != 0 or ring < 0x100000 or ring > 0x20000000 - 256 or ring % 128 != 0 or
        rd(b + 0x3808) != 256 or head >= 16 or head != rd(b + 0x3818)) return error.FirmwareRing;
    const pages = try bs.allocatePages(.{ .address = @ptrFromInt(root) }, .loader_data, 8);
    if (@intFromPtr(pages.ptr) != root) return error.Arena;
    @memset(std.mem.sliceAsBytes(pages), 0);
    bs.restoreTpl(prior);
    // The caller is done. Allow the firmware network stack to run and
    // require one further transmission outside our caller ledger.
    for (0..3000) |_| {
        if (rd(b + 0x3810) != head) break;
        try bs.stall(1000);
    } else return error.NoFirmwareSend;
    const previous = bs.raiseTpl(.callback);
    const last = (head + 1) % 16;
    if (rd(b + 0x3810) != last or rd(b + 0x3818) != last or rd(b + 0x3800) != ring) return error.FirmwareSend;
    try checkpoint("firmware send=1", 1);
    bs.restoreTpl(previous);
    const map = try bs.getMemoryMap(&buffer);
    if (bs._exitBootServices(efi.handle, map.info.key) != .success) return error.Exit;
    asm volatile ("cli");
    if (efi.system_table.boot_services != null) return error.BootServices;
    for (hw.bars) |bar| {
        for ([_]usize{ 0xd0, 0x100, 0x400, 0x3800, 0x3804, 0x3808, 0x3810, 0x3818 }) |offset| {
            if (rd(bar + offset) != 0) return error.Queue;
        }
    }
    try checkpoint("exit cleared=2", 2);
    try isolate(scenario);
    var nic: hw.Nic = .{ .bar = hw.bars[1], .desc = root + 6 * page };
    try nic.prepare();
    try nic.queue();
    try nic.complete();
    fixture.log("isolated peer=1", .{});
    if (scenario == .exit_stall) fixture.halt();
    try challenge(ring, last);
    try nic.queue();
    try nic.complete();
    fixture.log("blocked firmware descriptor peer=2", .{});
    fixture.halt();
}
