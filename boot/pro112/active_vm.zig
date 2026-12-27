// Q35/OVMF only. A cooperative predecessor and two unplugged e1000s.
// Never return these pages to firmware or expose this code in a native recipe.
const std = @import("std");
const efi = std.os.uefi;
const Pci = @import("pci.zig").Pci;
const Services = efi.tables.BootServices;
const fixture = @import("release_vm.zig");
const log = fixture.log;
pub const vtd = 0xfed90000;
const ring = (1 << 39) + 0x1000;
const frame = ring + 0x1000;
pub const page = 4096;
pub const bars = [_]usize{ 0x800a0000, 0x80080000 };

pub fn rd(address: usize) u32 {
    return @as(*volatile u32, @ptrFromInt(address)).*;
}
pub fn wr(address: usize, value: u32) void {
    @as(*volatile u32, @ptrFromInt(address)).* = value;
}
pub fn load(address: usize) u64 {
    return @as(*volatile u64, @ptrFromInt(address)).*;
}
pub fn store(address: usize, value: u64) void {
    @as(*volatile u64, @ptrFromInt(address)).* = value;
}
fn barrier() void {
    asm volatile ("mfence" ::: .{ .memory = true });
}

pub fn checkIommu() !void {
    if (rd(vtd) != 0x10 or load(vtd + 8) != 0x80d2008c222f0606 or
        load(vtd + 16) != 0xf42 or rd(vtd + 0x1c) != 0 or load(vtd + 0x20) != 0 or rd(vtd + 0x34) != 0 or
        load(vtd + 0x28) != 0 or load(vtd + 0xf8) != 0) return error.ForeignIommu;
}

pub fn enable(r: usize) !void {
    barrier();
    wr(vtd + 0x20, @intCast(r));
    wr(vtd + 0x18, 0x40000000);
    if (rd(vtd + 0x1c) != 0x40000000 or load(vtd + 0x20) != r) return error.Root;
    wr(vtd + 0x18, 0x80000000);
    if (rd(vtd + 0x1c) != 0xc0000000) return error.Translation;
}

fn picReady() !void {
    // Check IRQ10 and IRQ11 on the legacy path as well as the APIC.
    for ([_]u8{ 0x0a, 0x0b }) |cmd| {
        asm volatile ("outb %[v], $0xa0"
            :
            : [v] "{al}" (cmd),
        );
        const pending = asm volatile ("inb $0xa0, %[v]"
            : [v] "={al}" (-> u8),
        );
        if (pending & 12 != 0) return error.PendingPic;
    }
    asm volatile ("outb %[v], $0xa0"
        :
        : [v] "{al}" (@as(u8, 0x0a)),
    );
}

fn level() u8 {
    return asm volatile ("inb %[p], %[v]"
        : [v] "={al}" (-> u8),
        : [p] "{dx}" (@as(u16, 0x4d1)),
    );
}

fn routes() !void {
    const master = asm volatile ("inb $0x21, %[v]"
        : [v] "={al}" (-> u8),
    );
    const slave = asm volatile ("inb $0xa1, %[v]"
        : [v] "={al}" (-> u8),
    );
    if (master != 255 or slave != 255) return error.Pic;
    for (10..24) |pin| {
        wr(0xfec00000, @intCast(0x10 + 2 * pin));
        if (rd(0xfec00010) != 0x10000) return error.Route;
    }
}

pub fn identify(bs: *Services, handle: efi.Handle, n: usize) !void {
    const io = try bs.openProtocol(Pci, handle, .{ .get_protocol = .{ .agent = efi.handle } }) orelse return error.NoPci;
    if (try io.cfg(0x10) != bars[n] or try io.cfg(0x34) != 0 or try io.cfg(0x3c) != 0x10a + n) return error.WrongBar;
    try bs.closeProtocol(handle, Pci, efi.handle, null);
}

fn empty(head: u32, tail: u32) bool {
    return head < 16 and head == tail;
}

test "a completed OVMF transmission can leave an empty ring at a nonzero index" {
    for (0..16) |i| {
        const head: u32 = @intCast(i);
        try std.testing.expect(empty(head, head));
        try std.testing.expect(!empty(head, (head + 1) % 16));
    }
    try std.testing.expect(!empty(16, 16));
}

pub const Nic = struct {
    bar: usize,
    desc: usize,
    head: u32 = 0,

    pub fn prepare(self: Nic) !void {
        const b = self.bar;
        if (rd(b + 0x100) & 2 != 0 or rd(b + 0x3810) != rd(b + 0x3818)) return error.Busy;
        wr(b + 0xd8, 0xffffffff);
        _ = rd(b + 0xc0);
        wr(b + 0x400, 0);
        wr(b + 0x3800, @truncate(ring));
        wr(b + 0x3804, ring >> 32);
        wr(b + 0x3808, 128);
        wr(b + 0x3810, self.head);
        wr(b + 0x3818, self.head);
        wr(b + 0xd0, 3);
    }

    // The tail is visible while the transmit engine is disabled. Require
    // the queued descriptor and its untouched writeback before resuming.
    pub fn queue(self: Nic) !void {
        const p = self.desc + 16 * self.head;
        if (self.head >= 7 or load(p) != 0 or load(p + 8) != 0 or rd(self.bar + 0x400) & 2 != 0) return error.Reuse;
        store(p, frame);
        store(p + 8, 0x0b000040);
        barrier();
        wr(self.bar + 0x3818, self.head + 1);
        if (rd(self.bar + 0x3810) != self.head or rd(self.bar + 0x3818) != self.head + 1 or load(p + 8) != 0x0b000040) return error.NotQueued;
    }

    pub fn complete(self: *Nic) !void {
        const b = self.bar;
        const p = self.desc + 16 * self.head;
        wr(b + 0x400, 0xa);
        for (0..10000) |_| {
            if (rd(b + 0x3810) == self.head + 1 and load(p + 8) == 0x10b000040) break;
        } else return error.NoWriteback;
        wr(b + 0x400, 0);
        const cause = rd(b + 0xc0);
        if (cause & 3 != 3 or rd(b + 0xc0) != 0 or rd(b + 0x3810) != rd(b + 0x3818) or load(p) != frame) return error.NotRetired;
        self.head += 1;
    }
};

pub const Window = struct {
    root: usize,
    target: Nic,
    peer: Nic,
    challenged: bool = false,

    pub fn start(bs: *Services, target: efi.Handle, peer: efi.Handle, scenario: fixture.Scenario) !Window {
        try identify(bs, target, 0);
        try identify(bs, peer, 1);
        const pages = try bs.allocatePages(.{ .address = @ptrFromInt(0x10000000) }, .loader_data, 14);
        const r = @intFromPtr(pages.ptr);
        log("arena={x}", .{r});
        if (r != 0x10000000) return error.Arena;
        try checkIommu();
        // No EFI calls or timer callbacks while exchanging the emulated rings.
        // On error the test exits the VM without handing control back to firmware.
        const previous = bs.raiseTpl(.high_level);
        try routes();
        try picReady();
        if (level() != 0) return error.WrongElcr;
        asm volatile ("outb %[v], %[p]"
            :
            : [v] "{al}" (@as(u8, 12)),
              [p] "{dx}" (@as(u16, 0x4d1)),
        );
        if (level() != 12) return error.NoLevel;
        for (bars) |b| {
            const head = rd(b + 0x3810);
            if (rd(b + 0x100) != 0x400801a or rd(b + 0x400) != 0x400fa or
                rd(b + 0x2808) != 0x100 or rd(b + 0x3808) != 0x100 or
                !empty(head, rd(b + 0x3818)) or rd(b + 0xd0) != 0) return error.FirmwareQueue;
            wr(b + 0x100, 0);
            wr(b + 0x400, 0);
            if (rd(b + 0x100) != 0 or rd(b + 0x400) != 0 or rd(b + 0x3810) != head or rd(b + 0x3818) != head) return error.FirmwareBusy;
        }
        // Root, context, two four-level trees, two TX rings, two frames.
        // Both devices issue identical IOVAs into disjoint physical pages.
        @memset(std.mem.sliceAsBytes(pages), 0);
        store(r, r + page + 1);
        for ([_]usize{ 0x28, 0x30 }, 0..) |rid, n| {
            const top = r + (2 + n * 4) * page;
            store(r + page + 16 * rid, top + 1);
            store(r + page + 16 * rid + 8, (n + 1) * 256 + 2);
            store(top + 8, top + page + 3);
            store(top + page, top + 2 * page + 3);
            store(top + 2 * page, top + 3 * page + 3);
            const permissions: usize = if (scenario == .write_blocked and n == 0) 1 else 3;
            store(top + 3 * page + 8, r + (10 + n) * page + permissions);
            store(top + 3 * page + 16, r + (12 + n) * page + 1);
            store(r + (12 + n) * page, 0x0102030405060708 + n);
        }
        // Only the boot AHCI requester has pass-through in this fixture.
        store(r + page + 16 * 0xfa, 9);
        store(r + page + 16 * 0xfa + 8, 0x302);
        try enable(r);
        var w: Window = .{ .root = r, .target = .{ .bar = bars[0], .desc = r + 10 * page }, .peer = .{ .bar = bars[1], .desc = r + 11 * page } };
        try w.target.prepare();
        try w.peer.prepare();
        try w.target.queue();
        w.target.complete() catch |err| {
            if (scenario != .write_blocked or err != error.NoWriteback) return err;
            if (rd(bars[0] + 0x3810) != 1 or load(w.target.desc + 8) != 0x0b000040) return error.UnexpectedProgress;
            try w.fault();
            log("refused head=1 writeback=0 fault=0", .{});
            fixture.halt();
        };
        if (scenario == .write_blocked) return error.MissingFault;
        try w.target.queue();
        try w.peer.queue();
        try w.peer.complete();
        log("queued target=1 peer=1", .{});
        try w.target.complete();
        wr(bars[0] + 0xd8, 0xffffffff);
        if (rd(bars[0] + 0xd0) != 0 or rd(bars[0] + 0xc0) != 0) return error.Pending;
        // Remove the requester before invalidating. Keep all memory pinned.
        store(r + page + 0x280, 0);
        barrier();
        wr(vtd + 0x2c, 0xa0000000);
        if (load(vtd + 0x28) != 0x2800000000000000 or load(vtd + 0xf8) != 0) return error.Context;
        if (rd(vtd + 0x34) != 0) return error.PriorFault;
        // Global IOTLB invalidation. The negative control omits one
        // drain request while still receiving a successful invalidation.
        wr(vtd + 0xfc, if (scenario == .half_drain) 0x90010000 else 0x90030000);
        w.check() catch |err| {
            if (scenario != .half_drain or err != error.Drain or load(vtd + 0xf8) != 0x1201000000000000) return err;
            log("refused incomplete drain", .{});
            fixture.halt();
        };
        if (scenario == .half_drain) return error.MissingRefusal;
        log("retired target=2 drains=3", .{});
        bs.restoreTpl(previous);
        return w;
    }

    pub fn challenge(self: *Window, silent: bool) !void {
        const b = bars[0];
        // Reuse the old IOVA after disconnect while PCI bus mastering is
        // still enabled. Only the missing requester context should stop it.
        try self.target.prepare();
        try self.target.queue();
        wr(b + 0x400, 0xa);
        if (silent) fixture.halt();
        wr(b + 0x400, 0);
        const cause = rd(b + 0xc0);
        wr(b + 0xd8, 0xffffffff);
        if (cause != 2 or rd(b + 0xc0) != 0 or rd(b + 0xd0) != 0 or rd(b + 0x3810) != 3 or load(self.target.desc + 40) != 0x0b000040) return error.DeniedDescriptor;
        self.challenged = true;
        try self.fault();
        log("blocked read=1 writeback=0 intx=clear", .{});
        try picReady();
    }

    fn fault(self: *Window) !void {
        if (!self.challenged) {
            if (rd(vtd + 0x34) != 0 or load(vtd + 0x228) != 0) return error.EarlyFault;
        } else if (rd(vtd + 0x34) != 2 or load(vtd + 0x220) != ring or load(vtd + 0x228) != 0xc000000200000028) return error.WrongFault;
    }

    pub fn check(self: *Window) !void {
        try routes();
        try picReady();
        if (level() != 12) return error.LostRoute;
        if (rd(vtd + 0x1c) != 0xc0000000 or load(vtd + 0x20) != self.root or load(self.root + page + 0x280) != 0 or
            load(vtd + 0x28) != 0x2800000000000000 or load(vtd + 0xf8) != 0x1203000000000000) return error.Drain;
        try self.fault();
        try self.peer.queue();
        try self.peer.complete();
        try self.fault();
        try picReady();
    }
};
