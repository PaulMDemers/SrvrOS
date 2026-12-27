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
pub const terminal_label = "09m  CPU mapping";
pub var measurement: []const u8 = "";
var report: [232]u8 = undefined;

const Report = extern struct {
    tables: u32,
    aliases: u32,
    identity: u32,
    non_uc: u32,
    level: u32,
    writable: u32,
    user: u32,
    executable: u32,
    index: u32,
    mt: u32,
    pt: u32,
    effective: u32,
    wp: u32,
    descriptor: u32,
    failed_level: u32,
    uc_slots: u32,
};
extern fn pro121_mapping([*]const u8, usize, usize, *Report) c_int;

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
    const status = pro121_mapping(map.ptr, map.info.len, map.info.descriptor_size, &r);
    if (fixture and @import("profile").drift) {
        if (status != 0) return error.NoBaseline;
        if (pro121_mapping(map.ptr, 0, map.info.descriptor_size, &r) != 1) return error.BadControl;
        return error.MapRefused;
    }
    const root = @import("root");
    if (status != 0) {
        root.measurement = try std.fmt.bufPrint(&report, "PRO STOP CPU {x:0>16} REFUSE={d}\r\nL={d} type={d} tables={d} WP={d} M={d} UC={x}\r\nNo VT-d read. Loader stopped.", .{ release, status, r.failed_level, r.descriptor, r.tables, r.wp, r.mt, r.uc_slots });
        return;
    }
    root.measurement = try std.fmt.bufPrint(&report, "PRO STOP CPU {x:0>16} x2\r\nTables={d} aliases={d} id={d} nonUC={d}\r\nL={d} WUX={d}{d}{d} WP={d} UC={x} index={d} M/P/E={d}/{d}/{d}\r\nNo VT-d read. Loader stopped.", .{ release, r.tables, r.aliases, r.identity, r.non_uc, r.level, r.writable, r.user, r.executable, r.wp, r.uc_slots, r.index, r.mt, r.pt, r.effective });
}

fn survey() anyerror!efi.Status {
    return observer.launch(if (@hasDecl(@import("root"), "panel_fixture")) @import("fixture.zig").Model else observer.Native);
}
pub fn main() efi.Status {
    return @import("origin.zig").run(survey);
}
