// Pro12,1 Apple 186.0.0.0.0 only. Read the installed protocol tables as
// integers. No invocation of PCI Map, Unmap, or either private protocol.
const std = @import("std");
const efi = std.os.uefi;
const Services = efi.tables.BootServices;
const identity = @import("cpu_io_discovery.zig");
const provider = @import("cpu_provider.zig");
const Pci = @import("observer.zig").Pci;

fn guid(comptime hex: *const [32]u8) [16]u8 {
    var bytes: [16]u8 = undefined;
    _ = std.fmt.hexToBytes(&bytes, hex) catch unreachable;
    return bytes;
}
const dma: efi.Guid align(8) = @bitCast(guid("a84516f99627e611a7dcb8e8562cbafa"));
const info: efi.Guid align(8) = @bitCast(guid("95dac5c55c7de645b2f13fd52bb10077"));
pub const pci = provider.Profile{
    .runtime = false,
    .file = guid("200a487f197a6447a5ca4e9b8aecaf1e"),
    .size = 0x10e00,
    .text = 0x240,
    .end = 0x104c0,
    .hash = "c39746fa154337dc4f61d08f9816de91401b5c95226528c9940f95e3409d5f9e".*,
    .table = 0x10860,
    .revision = 0x20000,
    .slots = .{ 0xd448, 0xd48f, 0, 0 },
    .count = 2,
};
pub const os = provider.Profile{
    .runtime = false,
    .file = guid("9bd6ce2e93278843ba3c823040ebccd2"),
    .size = 0xc40,
    .text = 0x240,
    .end = 0xae0,
    .hash = "8bfe7e2064c35295d87689c2aef2739a9f2e5de83282b10b302d5ec92afe59d9".*,
    .table = 0xb40,
    .revision = 3,
    .slots = .{ 0x488, 0x4db, 0x52e, 0x539 },
};

const Dispatch = struct { address: usize, map: usize, unmap: usize };
const Sample = struct {
    pci_image: provider.Observation,
    os_image: provider.Observation,
    dispatch: Dispatch,
    flags: u64,
};

fn dispatch(bs: *Services, controller: efi.Handle, base: usize) !Dispatch {
    const p: *const volatile Pci = (try bs.openProtocol(Pci, controller, .{ .get_protocol = .{} })) orelse return error.NoPci;
    const d = Dispatch{ .address = @intFromPtr(p), .map = p.map, .unmap = p.unmap };
    try checkDispatch(d, base);
    return d;
}
fn checkDispatch(d: Dispatch, base: usize) !void {
    if (d.map != base + 0xb133 or d.unmap != base + 0xb27b) return error.SsdDispatch;
}

fn image(bs: *Services, id: *const efi.Guid, comptime profile: provider.Profile, step: *[]const u8) !provider.Observation {
    const binding = try identity.unique(bs, id);
    const found = try provider.checked(bs, binding, profile, step);
    if (!std.meta.eql(binding, try identity.unique(bs, id))) return error.BindingDrift;
    return found;
}
fn sample(bs: *Services, controller: efi.Handle, step: *[]const u8) !Sample {
    @import("provider_progress.zig").show("09f  PCI DMA provider");
    step.* = "PCI protocol";
    const a = try image(bs, &dma, pci, step);
    step.* = "SSD PCI dispatch";
    const d = try dispatch(bs, controller, a.image.base);
    @import("provider_progress.zig").show("09f  OS policy provider");
    step.* = "policy protocol";
    const b = try image(bs, &info, os, step);
    if (a.count != b.count or a.image.handle == b.image.handle) return error.CensusDrift;
    // Fixed fields inside the checked image extents. No root, context,
    // policy method or device address is read from these private fields.
    @import("provider_progress.zig").show("09f  PCI exit policy");
    step.* = "active and flags";
    const active: *const volatile u8 = @ptrFromInt(a.image.base + 0x108c8);
    const flags: *const volatile u64 = @ptrFromInt(b.image.base + 0xb98);
    if (active.* != 1) return error.ProviderInactive;
    return .{ .pci_image = a, .os_image = b, .dispatch = d, .flags = flags.* };
}

pub fn observe(bs: *Services, controller: efi.Handle, step: *[]const u8) !u2 {
    const a = try sample(bs, controller, step);
    const b = try sample(bs, controller, step);
    step.* = "policy comparison";
    const bits = try selector(a.flags, b.flags);
    if (!std.meta.eql(a, b)) return error.PolicyDrift;
    return bits;
}

pub fn selector(a: u64, b: u64) !u2 {
    if (a != b) return error.PolicyDrift;
    return @truncate(b);
}

pub fn describe(release: u64, bits: u2, buf: *[220]u8) ![]const u8 {
    const predicted: []const u8 = switch (bits) {
        0, 2 => "disable TE and IRE",
        1 => "clear roots and IRE",
        3 => "clear roots",
    };
    return std.fmt.bufPrint(buf, "PRO STOP POLICY {x:0>16} x2\r\nPCI active=1 SSD dispatch=match OS=v3 bits={d}\r\nPredicted: {s}\r\nExit unobserved. No grant. Loader stopped.", .{ release, bits, predicted });
}

test "only the low bits select the predicted branch but any drift refuses" {
    const t = std.testing;
    var buf: [220]u8 = undefined;
    for ([_][]const u8{ "disable TE and IRE", "clear roots and IRE", "disable TE and IRE", "clear roots" }, 0..) |expected, i| {
        const flags: u64 = 0x8000000000000100 | i;
        const message = try describe(0x0123456789abcdef, try selector(flags, flags), &buf);
        try t.expect(std.mem.indexOf(u8, message, expected) != null);
        try t.expect(std.mem.endsWith(u8, message, "Exit unobserved. No grant. Loader stopped."));
        for (0..64) |bit| try t.expectError(error.PolicyDrift, selector(flags, flags ^ (@as(u64, 1) << @intCast(bit))));
    }
}

test "SSD dispatch must match both specific methods of the owner" {
    const t = std.testing;
    const base = 0x100000;
    var d = Dispatch{ .address = 0x400000, .map = base + 0xb133, .unmap = base + 0xb27b };
    try checkDispatch(d, base);
    try t.expectError(error.SsdDispatch, checkDispatch(d, base + 4096));
    d.unmap += 1;
    try t.expectError(error.SsdDispatch, checkDispatch(d, base));
    d.unmap -= 1;
    d.map += 1;
    try t.expectError(error.SsdDispatch, checkDispatch(d, base));
}

test "both versioned layouts check every relocated method and exact revision" {
    const t = std.testing;
    var data: [0x11000]u8 align(4096) = @splat(0);
    for ([_]provider.Profile{ pci, os }) |model| {
        var profile = model;
        var digest: [32]u8 = undefined;
        std.crypto.hash.sha2.Sha256.hash(data[profile.text..profile.end], &digest, .{});
        profile.hash = std.fmt.bytesToHex(digest, .lower);
        const words: [*]u64 = @ptrCast(@alignCast(&data[profile.table]));
        words[0] = profile.revision.?;
        for (profile.slots[0..profile.count], 1..) |offset, i| words[i] = @intFromPtr(&data) + offset;
        try provider.inspect(&data, profile);
        for (0..profile.count + 1) |i| {
            words[i] ^= 1;
            try t.expectError(if (i == 0) error.Revision else error.MethodOffset, provider.inspect(&data, profile));
            words[i] ^= 1;
        }
        data[profile.end - 1] ^= 1;
        try t.expectError(error.ProviderText, provider.inspect(&data, profile));
        data[profile.end - 1] ^= 1;
    }
}
