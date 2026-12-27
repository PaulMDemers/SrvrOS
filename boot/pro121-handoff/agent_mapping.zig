// Terminal, pre-Limine census. The loader is never started.
const std = @import("std");
const efi = std.os.uefi;
const observer = @import("observer.zig");
pub const separate_observer = true;
pub const agents = @import("agents.zig");
pub const reportRefusal = @import("agent_hold.zig").reportRefusal;
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;
pub const provider_survey = true;
pub const terminal_label = "09m  CPU aliases";
pub var measurement: []const u8 = "";
var report: [232]u8 = undefined;

const Mapping = extern struct {
    address: u64,
    level: u32,
    writable: u32,
    user: u32,
    executable: u32,
    index: u32,
    mt: u32,
    pt: u32,
    effective: u32,
};

const Report = extern struct {
    tables: u32,
    aliases: u32,
    identity: u32,
    non_uc: u32,
    wp: u32,
    descriptor: u32,
    failed_level: u32,
    uc_slots: u32,
    direct: Mapping,
    other: Mapping,
};

comptime {
    if (@sizeOf(Mapping) != 40 or @sizeOf(Report) != 112) @compileError("EFI report ABI");
}

extern fn pro121_aliases([*]const u8, usize, usize, *Report) c_int;
extern fn pro121_model_pair(*Report) c_int;

fn line(buf: []u8, kind: u8, m: Mapping) !usize {
    return (try std.fmt.bufPrint(buf, "{c}={x:0>16} L={d} WUX={d}{d}{d} i={d} MPE={d}{d}{d}\r\n", .{ kind, m.address, m.level, m.writable, m.user, m.executable, m.index, m.mt, m.pt, m.effective })).len;
}

fn describe(release: u64, r: Report, comptime label: []const u8) ![]const u8 {
    if (r.identity != 1 or r.direct.address != 0xfed91000 or r.direct.level == 0 or
        r.aliases < 1 or r.aliases > 2 or (r.aliases == 2) != (r.other.level != 0) or
        r.other.address == r.direct.address) return error.MappingCount;
    var n = (try std.fmt.bufPrint(&report, "PRO STOP " ++ label ++ " {x:0>16} x2\r\nT={d} N={d} nonUC={d} WP={d} UC={x}\r\n", .{ release, r.tables, r.aliases, r.non_uc, r.wp, r.uc_slots })).len;
    n += try line(report[n..], 'I', r.direct);
    if (r.aliases == 2) n += try line(report[n..], 'A', r.other);
    // Detect photo transcription errors, including leading digits of high VAs.
    const crc = std.hash.Crc32.hash(report[0..n]);
    n += (try std.fmt.bufPrint(report[n..], "CRC={x:0>8} No VT-d read. Loader stopped.", .{crc})).len;
    return report[0..n];
}

pub fn beforeLimine(bs: *efi.tables.BootServices, release: u64) !void {
    const fixture = @hasDecl(@import("root"), "panel_fixture");
    const step = &agents.routes.step;
    step.* = "EFI coverage";
    if (!fixture) {
        try @import("peer_root").verifyTopology(bs);
    }
    const info = try bs.getMemoryMapInfo();
    if (info.len > 4088 or info.descriptor_size < 40 or info.descriptor_size > 256) return error.BadMap;
    const scratch = try bs.allocatePool(.loader_data, (info.len + 8) * info.descriptor_size);
    defer bs.freePool(scratch.ptr) catch @panic("map scratch");
    const map = try bs.getMemoryMap(scratch);
    if (map.info.descriptor_version != 1 or map.info.descriptor_size != info.descriptor_size or
        map.info.len > info.len + 8) return error.BadMap;
    if (!fixture) try @import("prelimine.zig").checkMap(map);
    step.* = "CPU walk";
    var r = std.mem.zeroes(Report);
    const status = pro121_aliases(map.ptr, map.info.len, map.info.descriptor_size, &r);
    if (fixture and @import("profile").drift) {
        if (status != 0) return error.NoBaseline;
        if (pro121_aliases(map.ptr, 0, map.info.descriptor_size, &r) != 1) return error.BadControl;
        return error.MapRefused;
    }
    const root = @import("root");
    if (status != 0) {
        root.measurement = try std.fmt.bufPrint(&report, "PRO STOP ALIAS {x:0>16} REFUSE={d}\r\nL={d} type={d} tables={d} WP={d} UC={x}\r\nNo VT-d read. Loader stopped.", .{ release, status, r.failed_level, r.descriptor, r.tables, r.wp, r.uc_slots });
        return;
    }
    if (fixture and @import("profile").pair) {
        // Verify the real OVMF walk before showing a separately marked RAM fixture.
        if (r.aliases != 1 or r.identity != 1 or r.non_uc != 0 or pro121_model_pair(&r) != 0) return error.BadModel;
        root.measurement = try describe(release, r, "MODEL");
    } else {
        root.measurement = try describe(release, r, if (fixture) "OVMF" else "ALIAS");
    }
}

fn survey() anyerror!efi.Status {
    return observer.launch(if (@hasDecl(@import("root"), "panel_fixture")) @import("fixture.zig").Model else observer.Native);
}
pub fn main() efi.Status {
    return @import("origin.zig").run(survey);
}
