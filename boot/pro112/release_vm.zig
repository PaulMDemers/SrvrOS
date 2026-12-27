// Disposable Q35/OVMF only. Never linked into the native PCI observer.
const std = @import("std");
const efi = std.os.uefi;
const Pci = @import("pci.zig").Pci;
const clients = @import("clients.zig");
const Handle = efi.Handle;
const Entry = efi.tables.ProtocolInformationEntry;
const Services = efi.tables.BootServices;

fn fixture() bool {
    const features = asm volatile ("cpuid"
        : [features] "={ecx}" (-> u32),
        : [leaf] "{eax}" (@as(u32, 1)),
        : .{ .eax = true, .ebx = true, .edx = true });
    if (features & (1 << 31) == 0) return false;
    asm volatile ("outw %[v], %[port]"
        :
        : [v] "{ax}" (@as(u16, 0)),
          [port] "{dx}" (@as(u16, 0x510)),
    );
    for ("QEMU") |expected| {
        const byte = asm volatile ("inb %[port], %[v]"
            : [v] "={al}" (-> u8),
            : [port] "{dx}" (@as(u16, 0x511)),
        );
        if (byte != expected) return false;
    }
    return true;
}

pub fn log(comptime fmt: []const u8, args: anytype) void {
    var buf: [256]u8 = undefined;
    const msg = std.fmt.bufPrint(&buf, fmt ++ "\n", args) catch unreachable;
    for (msg) |b| asm volatile ("outb %[b], %[port]"
        :
        : [b] "{al}" (b),
          [port] "{dx}" (@as(u16, 0xe9)),
    );
}
fn finish(status: u32) noreturn {
    asm volatile ("outl %[b], %[port]"
        :
        : [b] "{eax}" (status),
          [port] "{dx}" (@as(u16, 0xf4)),
    );
    while (true) asm volatile ("hlt");
}

pub const Scenario = enum(u8) {
    unbound = 0xa1,
    wrong_driver = 0xa2,
    released = 0xa3,
    fenced = 0xa4,
    recovery = 0xa5,
    silent = 0xa6,
    contained = 0xa7,
    write_blocked = 0xa8,
    half_drain = 0xa9,
    gap_halt = 0xaa,
    snp_unknown = 0xab,
    snp_missing = 0xac,
    snp_matched = 0xad,
    snp_split = 0xae,
    snp_late = 0xaf,
    snp_collected = 0xb0,
    snp_guarded = 0xb1,
    snp_stolen = 0xb2,
    snp_outside = 0xb3,
    snp_hidden = 0xb4,
    exit_held = 0xb5,
    exit_returned = 0xb6,
    exit_partial = 0xb7,
    exit_stall = 0xb8,
    exit_inherited = 0xb9,

    pub fn exits(self: Scenario) bool {
        return switch (self) {
            .exit_held, .exit_returned, .exit_partial, .exit_stall, .exit_inherited => true,
            else => false,
        };
    }
};

pub fn main() efi.Status {
    if (!fixture()) return .unsupported;
    const mode = asm volatile ("inb %[port], %[v]"
        : [v] "={al}" (-> u8),
        : [port] "{dx}" (@as(u16, 0xe9)),
    );
    const scenario = std.enums.fromInt(Scenario, mode) orelse return .unsupported;
    log("scenario {s}", .{@tagName(scenario)});
    run(efi.system_table.boot_services orelse return .unsupported, scenario) catch |err| {
        log("FAIL {s}", .{@errorName(err)});
        finish(0x11);
    };
    log("PASS", .{});
    finish(0x10);
}

const Device = struct {
    handle: Handle,
    command: u16,
    rid: u16,
    id: u32,

    fn read(bs: *Services, h: Handle) !Device {
        const p = try bs.openProtocol(Pci, h, .{ .get_protocol = .{ .agent = efi.handle } }) orelse return error.NoPci;
        errdefer bs.closeProtocol(h, Pci, efi.handle, null) catch {};
        var seg: usize = 0;
        var bus: usize = 0;
        var dev: usize = 0;
        var fun: usize = 0;
        if (p.location(p, &seg, &bus, &dev, &fun) != .success or seg != 0 or bus != 0 or dev > 31 or fun > 7)
            return error.BadLocation;
        const d: Device = .{ .handle = h, .command = @truncate(try p.cfg(4)), .rid = @intCast(dev << 3 | fun), .id = try p.cfg(0) };
        try bs.closeProtocol(h, Pci, efi.handle, null);
        return d;
    }
};

const Rig = struct {
    target: Device,
    peer: Device,
    disk: Device,

    fn identify(bs: *Services) !Rig {
        const handles = try bs.locateHandleBuffer(.{ .by_protocol = &Pci.guid }) orelse return error.NoPci;
        defer bs.freePool(@ptrCast(handles.ptr)) catch {};
        if (handles.len != 6) return error.ForeignMachine;
        var rig: Rig = undefined;
        var seen: u8 = 0;
        for (handles) |h| {
            const d = try Device.read(bs, h);
            const ids = [_]u32{ 0x29c08086, 0x100e8086, 0x100e8086, 0x29188086, 0x29228086, 0x29308086 };
            const slot: u3 = switch (d.rid) {
                0 => 0,
                0x28 => 1,
                0x30 => 2,
                0xf8 => 3,
                0xfa => 4,
                0xfb => 5,
                else => return error.ForeignMachine,
            };
            if (d.id != ids[slot] or d.command != 7) return error.ForeignMachine;
            seen |= @as(u8, 1) << slot;
            switch (slot) {
                1 => rig.target = d,
                2 => rig.peer = d,
                4 => rig.disk = d,
                else => {},
            }
        }
        if (seen != 63) return error.MissingDevice;
        return rig;
    }
};

fn sentinel(bs: *Services) !void {
    const Image = efi.protocol.LoadedImage;
    const Fs = efi.protocol.SimpleFileSystem;
    const image = try bs.openProtocol(Image, efi.handle, .{ .get_protocol = .{ .agent = efi.handle } }) orelse return error.NoImage;
    const disk = image.device_handle orelse return error.NoDisk;
    try bs.closeProtocol(efi.handle, Image, efi.handle, null);
    const fs = try bs.openProtocol(Fs, disk, .{ .get_protocol = .{ .agent = efi.handle } }) orelse return error.NoFs;
    const root = try fs.openVolume();
    const file = try root.open(std.unicode.utf8ToUtf16LeStringLiteral("CHECK.TXT"), .read, .{});
    var buf: [64]u8 = undefined;
    if (!std.mem.eql(u8, buf[0..try file.read(&buf)], "SrvrOS disposable Q35 firmware release fixture\n")) return error.WrongDisk;
    try file.close();
    try root.close();
    try bs.closeProtocol(disk, Fs, efi.handle, null);
}

const Clients = struct {
    entries: [16]Entry = undefined,
    count: usize = 0,

    fn read(bs: *Services, d: Device) !Clients {
        var info: Clients = .{};
        var trace: clients.Trace = .{};
        info.count = try clients.get(bs, d.handle, &Pci.guid, &info.entries, &trace);
        return info;
    }

    fn manager(self: *const Clients, d: Device) !?Handle {
        var agent: ?Handle = null;
        for (self.entries[0..self.count]) |e| {
            if (e.open_count == 0 or e.agent_handle == efi.handle) return error.UnexpectedOpen;
            switch (e.attributes) {
                .by_handle_protocol, .get_protocol => continue,
                .by_driver, .by_driver_exclusive => {
                    if (agent != null or e.controller_handle != d.handle or e.open_count != 1) return error.Ambiguous;
                    agent = e.agent_handle orelse return error.NoAgent;
                },
                else => return error.UnexpectedMode,
            }
        }
        return agent;
    }

    fn compare(self: *const Clients, other: *const Clients, removed: ?Handle, exclusive: bool) !void {
        var skipped: usize = 0;
        var i: usize = 0;
        for (self.entries[0..self.count]) |e| {
            if (removed != null and e.agent_handle == removed and
                (e.attributes == .by_driver or e.attributes == .by_driver_exclusive))
            {
                skipped += 1;
                continue;
            }
            if (i >= other.count or !std.meta.eql(e, other.entries[i])) return error.ChangedClient;
            i += 1;
        }
        if (skipped != @as(usize, @intFromBool(removed != null)) or other.count != i + @as(usize, @intFromBool(exclusive))) return error.ChangedCount;
        if (exclusive) {
            const e = other.entries[i];
            if (e.agent_handle != efi.handle or e.controller_handle != null or e.attributes != .exclusive or e.open_count != 1)
                return error.WrongExclusive;
        }
    }
};

const Networks = struct {
    target: [3]Handle = undefined,
    peer: [3]Handle = undefined,

    fn read(bs: *Services, attached: bool) !Networks {
        const Net = efi.protocol.SimpleNetwork;
        const handles = try bs.locateHandleBuffer(.{ .by_protocol = &Net.guid }) orelse return error.NoNetwork;
        defer bs.freePool(@ptrCast(handles.ptr)) catch {};
        var result: Networks = .{};
        var target: usize = 0;
        var peer: usize = 0;
        for (handles, 0..) |handle, i| {
            for (handles[0..i]) |old| if (old == handle) return error.RepeatedNetwork;
            const net = try bs.openProtocol(Net, handle, .{ .get_protocol = .{ .agent = efi.handle } }) orelse return error.NoNetwork;
            const addr = net.mode.permanent_address[0..6];
            if (net.mode.hw_address_size != 6 or !std.mem.eql(u8, addr, net.mode.current_address[0..6]) or
                !std.mem.eql(u8, addr[0..5], &.{ 0x52, 0x54, 0, 1, 2 })) return error.ForeignNetwork;
            switch (addr[5]) {
                3 => {
                    if (target == result.target.len) return error.ExtraTarget;
                    result.target[target] = handle;
                    target += 1;
                },
                4 => {
                    if (peer == result.peer.len) return error.ExtraPeer;
                    result.peer[peer] = handle;
                    peer += 1;
                },
                else => return error.ForeignNetwork,
            }
            try bs.closeProtocol(handle, Net, efi.handle, null);
        }
        if (target != @as(usize, if (attached) 3 else 0) or peer != 3) return error.WrongNetworks;
        return result;
    }
};

const Guard = struct {
    networks: Networks,
    peer: Clients,
    disk: Clients,

    fn check(self: *const Guard, bs: *Services, rig: Rig, attached: bool) !void {
        try sentinel(bs);
        const now = try Networks.read(bs, attached);
        if (!std.meta.eql(self.networks.peer, now.peer)) return error.PeerHandles;
        if (attached and !std.meta.eql(self.networks.target, now.target)) return error.TargetHandles;
        for ([_]Device{ rig.peer, rig.disk }) |d| {
            if (!std.meta.eql(d, try Device.read(bs, d.handle))) return error.PeerCommand;
        }
        try self.peer.compare(&try Clients.read(bs, rig.peer), null, false);
        try self.disk.compare(&try Clients.read(bs, rig.disk), null, false);
    }
};

pub fn halt() noreturn {
    asm volatile ("cli");
    while (true) asm volatile ("hlt");
}

fn run(bs: *Services, scenario: Scenario) !void {
    const rig = try Rig.identify(bs);
    try sentinel(bs);
    const target = rig.target;
    const attached = scenario != .unbound;
    // Exclude normal firmware callbacks from the moment the target is
    // connected. Otherwise a firmware timer can transmit before our first
    // GetStatus. Never consume an unexpected prior return and proceed.
    const snp = scenario.exits() or switch (scenario) {
        .snp_unknown, .snp_missing, .snp_split, .snp_matched, .snp_late, .snp_collected => true,
        .snp_guarded, .snp_stolen, .snp_outside, .snp_hidden => true,
        else => false,
    };
    const prior = if (snp) bs.raiseTpl(.callback) else .application;
    if (attached) try bs.connectController(target.handle, null, null, true);
    try bs.connectController(rig.peer.handle, null, null, true);
    const guard: Guard = .{ .networks = try Networks.read(bs, attached), .peer = try Clients.read(bs, rig.peer), .disk = try Clients.read(bs, rig.disk) };
    _ = try guard.peer.manager(rig.peer) orelse return error.NoPeerDriver;
    const disk_driver = try guard.disk.manager(rig.disk) orelse return error.NoDiskDriver;
    const before = try Clients.read(bs, target);
    const agent = try before.manager(target);
    try guard.check(bs, rig, attached);
    if (!std.meta.eql(target, try Device.read(bs, target.handle))) return error.TargetCommand;
    if (!attached or scenario == .recovery) {
        if ((agent != null) != attached) return error.UnexpectedDriver;
        try before.compare(&try Clients.read(bs, target), null, false);
        log("fixture driver={d} peer=3 disk=ok writes=0", .{@intFromBool(attached)});
        return;
    }
    const driver = agent orelse return error.NoDriver;
    if (driver == disk_driver) return error.SharedBootDriver;
    try before.compare(&try Clients.read(bs, target), null, false);
    // Keep the caller pages across removal or boot services exit.
    if (snp) try @import("snp_vm.zig").run(bs, guard.networks.target, scenario);
    if (scenario.exits()) {
        return @import("exit_vm.zig").run(bs, scenario, prior, target.handle, rig.peer.handle);
    }
    const Window = @import("active_vm.zig").Window;
    var window: ?Window = switch (scenario) {
        .contained, .write_blocked, .half_drain, .gap_halt => try Window.start(bs, target.handle, rig.peer.handle, scenario),
        else => null,
    };
    const wrong = scenario == .wrong_driver;
    const status = bs._disconnectController(target.handle, if (wrong) disk_driver else driver, null);
    if (status != .success and !(wrong and status == .not_found)) {
        log("disconnect status={x}", .{@intFromEnum(status)});
        return error.Disconnect;
    }
    const after = try Clients.read(bs, target);
    if (wrong) {
        try before.compare(&after, null, false);
        if (!std.meta.eql(target, try Device.read(bs, target.handle))) return error.TargetCommand;
        try guard.check(bs, rig, true);
        log("refused driver=1 target=3 peer=3 disk=ok writes=0", .{});
        return;
    }
    try before.compare(&after, driver, false);
    if (try after.manager(target) != null or !std.meta.eql(target, try Device.read(bs, target.handle))) return error.NotReleased;
    try guard.check(bs, rig, false);
    log("released target=0 peer=3 disk=ok command=7", .{});
    if (scenario == .released or snp) halt();
    if (window) |*w| try w.check();
    // The fixture never asks EXCLUSIVE to displace a managing driver.
    try after.compare(&try Clients.read(bs, target), null, false);
    const pci = try bs.openProtocol(Pci, target.handle, .{ .exclusive = .{ .agent = efi.handle } }) orelse return error.NoExclusive;
    try after.compare(&try Clients.read(bs, target), null, true);
    if (try pci.cfg(0) != target.id or (try pci.cfg(4)) & 65535 != target.command) return error.TargetDrift;
    const write: *const fn (*Pci, u32, u32, usize, *const u16) callconv(efi.cc) efi.Status = @ptrFromInt(pci.cfg_write);
    const command: u16 = (target.command & ~@as(u16, 4)) | 0x400;
    if (window) |*w| try w.challenge(scenario == .gap_halt);
    const result = write(pci, 1, 4, 1, &command);
    // No result check, configuration readback or new progress record on this path.
    if (scenario == .silent) halt();
    if (result != .success or (try pci.cfg(4)) & 65535 != command) return error.Fence;
    try guard.check(bs, rig, false);
    try after.compare(&try Clients.read(bs, target), null, true);
    if (window) |*w| try w.check();
    log("fenced exclusive=1 target=0 peer=3 disk=ok command=1027 writes=1", .{});
    halt();
}
