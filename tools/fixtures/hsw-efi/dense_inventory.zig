// OVMF-only fixture for the production encoder and receipt transport.
const efi = @import("std").os.uefi;
const audit = @import("audit");

fn testGuid(value: u32) efi.Guid {
    return .{
        .time_low = value,
        .time_mid = 0x7654,
        .time_high_and_version = 0x3210,
        .clock_seq_high_and_reserved = 0x80,
        .clock_seq_low = 0,
        .node = .{ 1, 2, 3, 4, 5, 6 },
    };
}

fn sharedGuid(index: u8) efi.Guid {
    return switch (index) {
        0 => .{
            .time_low = 0x4cf5b200,
            .time_mid = 0x68b8,
            .time_high_and_version = 0x4ca5,
            .clock_seq_high_and_reserved = 0x9e,
            .clock_seq_low = 0xec,
            .node = .{ 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a },
        },
        1 => efi.protocol.GraphicsOutput.guid,
        2 => audit.eg2_private,
        3 => .{
            .time_low = 0x18a031ab,
            .time_mid = 0xb443,
            .time_high_and_version = 0x4d1a,
            .clock_seq_high_and_reserved = 0xa5,
            .clock_seq_low = 0xc0,
            .node = .{ 0x0c, 0x09, 0x26, 0x1e, 0x9f, 0x71 },
        },
        else => testGuid(index),
    };
}

fn inventory(_: *efi.tables.BootServices, out: *audit.Encoder, _: anytype) !void {
    try out.inventory(0xa0000000);
    try out.gop(2, 0xa0000000, 0x420000, 1408, true);
    for (1..25) |handle| {
        for (0..26) |index| {
            const id = sharedGuid(@intCast(index));
            try out.protocol(@intCast(handle), id);
            if (handle == 1 and index < 16) {
                try out.relationship(id, 3, 2, 8, 1);
                try out.relationship(id, 4, 1, 16, 0x100);
                try out.relationship(id, 5, 1, 48, 0xffffffff);
                try out.relationship(id, 6, 2, 8, 7);
            }
        }
        try out.protocol(@intCast(handle), testGuid(@intCast(0x100 + 2 * handle)));
        try out.protocol(@intCast(handle), testGuid(@intCast(0x101 + 2 * handle)));
        if (handle == 3)
            try out.image(@intCast(handle), testGuid(@intCast(0x1000 + handle)));
        if (handle == 4) try out.image(4, audit.coreeg2_file);
    }
    try out.coreeg2(.{ .observed = .{ .agent = 4, .metadata = .{
        .version = 0x10,
        .image_size = 0x9000,
        .code = 3,
        .data = 4,
        .callbacks = .{ 0x1000, 0x1100, 0x1200 },
    } } });
    const sample = [_]u32{ 0xc0000018, 0x98004400, 0x1600, 0, 0, 0x055502ff };
    try out.panel(.{ .observed = .{ sample, sample } });
    try out.exitModules(.{ .matched, .metadata_mismatch, .ambiguous, .not_seen });
    try out.complete(24, 1);
}

pub fn main() efi.Status {
    audit.writeReceipt(efi.system_table.boot_services orelse return .unsupported, inventory) catch return .device_error;
    return .success;
}
