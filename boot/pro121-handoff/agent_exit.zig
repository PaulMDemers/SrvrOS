// Terminal observation only. The sibling bootloader is loaded for the same
// preflight as agent_mapping but never started. No normal boot continuation.
const std = @import("std");
const efi = std.os.uefi;
const bs_t = efi.tables.BootServices;
const obs = @import("observer.zig");
const fixture = @hasDecl(@import("root"), "panel_fixture");
pub const separate_observer = true;
pub const agents = @import("agents.zig");
pub const reportRefusal = @import("agent_hold.zig").reportRefusal;
pub const wake_survey = true;
pub const grub_report = true;
pub const hold_failure = true;
pub const provider_survey = true;
pub const terminal_label = "09x  CPU exit";
pub var measurement: []const u8 = "";

const Panel = extern struct { base: u64, size: usize, width: u32, height: u32, stride: u32, format: u32 };
var active: Panel = undefined;
var scratch: [256 * 1024]u8 align(8) = undefined;
fn screen(bs: *bs_t) !Panel {
    const gop = efi.protocol.GraphicsOutput;
    const list = try bs.locateHandleBuffer(.{ .by_protocol = &gop.guid }) orelse return error.NoGop;
    defer bs.freePool(@ptrCast(list.ptr)) catch reportRefusal(error.CleanupFailed);
    if (list.len != 2) return error.OutputCount;
    var panel: ?Panel = null;
    for (list) |h| {
        const g = try agents.routes.borrowGop(bs, h);
        const mp: *const ?*gop.Mode = @ptrCast(&g.mode);
        const m = mp.* orelse return error.NoMode;
        const ip: *const ?*gop.Mode.Info = @ptrCast(&m.info);
        const i = ip.* orelse return error.NoInfo;
        if (m.size_of_info < @sizeOf(gop.Mode.Info) or m.mode >= m.max_mode) return error.Mode;
        const p = Panel{ .base = m.frame_buffer_base, .size = m.frame_buffer_size, .width = i.horizontal_resolution, .height = i.vertical_resolution, .stride = i.pixels_per_scan_line, .format = @intFromEnum(i.pixel_format) };
        if (fixture and p.base == 0 and p.size == 0) continue;
        if (p.format > 1 or p.width != p.stride or p.width < 800 or p.width > 4096 or p.height < 600 or p.height > 2160 or p.size < @as(u64, p.stride) * p.height * 4) return error.PanelExtent;
        if (!fixture and (p.base != 0xb0000000 or p.width != 2560 or p.height != 1600)) return error.ForeignPanel;
        if (panel) |prev| {
            if (prev.base != p.base or prev.stride != p.stride or prev.height != p.height or prev.format != p.format) return error.OutputDrift;
        }
        panel = p;
    }
    return panel orelse error.NoPanel;
}

pub fn beforeLimine(bs: *bs_t, _: u64) !void {
    agents.routes.step = "topology";
    if (!fixture) try @import("peer_root").verifyTopology(bs);
    agents.routes.step = "inherited panel";
    active = try screen(bs);
    bs.setWatchdogTimer(0, 0, null) catch return error.Watchdog;
}

extern fn pro121_terminal(*bs_t, efi.Handle, usize, [*]const u8, usize, usize, *const Panel, u64, u32) c_int;
pub fn terminalExit(bs: *bs_t, release: u64, cpu: obs.CpuSample) !void {
    comptime {
        if (@offsetOf(bs_t, "_exitBootServices") != 0xe8 or @sizeOf(Panel) != 32) @compileError("EFI ABI");
    }
    agents.routes.step = "final map";
    if (!std.meta.eql(active, try screen(bs))) return error.PanelDrift;
    const map = try bs.getMemoryMap(&scratch);
    if (map.info.descriptor_version != 1) return error.BadMap;
    if (!fixture) try @import("prelimine.zig").checkMap(map);
    agents.routes.step = "CPU baseline";
    const rc = pro121_terminal(bs, efi.handle, @intFromEnum(map.info.key), map.ptr, map.info.len, map.info.descriptor_size, &active, release, cpu.count);
    return switch (rc) {
        1 => error.CpuControls,
        2 => error.TableWalk,
        3 => error.AliasMismatch,
        4 => error.DisplayMapping,
        5 => error.Smi,
        else => error.UnexpectedReturn,
    };
}
fn survey() anyerror!efi.Status {
    return obs.launch(if (fixture) @import("fixture.zig").Model else obs.Native);
}
pub fn main() efi.Status {
    return @import("origin.zig").run(survey);
}
