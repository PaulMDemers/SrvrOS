// GRUB starts the probe. Only the early profile launches Limine itself.
const std = @import("std");
const efi = std.os.uefi;
const wire = @cImport(@cInclude("srvros/air_gpu_boot.h"));
const Record = wire.struct_air_gpu_boot;
const air71 = @hasDecl(wire, "SRVROS_AIR71_OBSERVER");
const subsystem: u32 = if (air71) 0x011a106b else 0x011b106b;
const scanout_pages = if (air71) wire.AIR71_OBSERVER_PAGES else wire.AIR_BOOT_SCANOUT_PAGES;
const cc = efi.cc;
const Services = efi.tables.BootServices;
const Status = efi.Status;
const Handle = efi.Handle;

fn guid(a: u32, b: u16, c: u16, d: [8]u8) efi.Guid {
    return .{ .time_low = a, .time_mid = b, .time_high_and_version = c, .clock_seq_high_and_reserved = d[0], .clock_seq_low = d[1], .node = d[2..8].* };
}
const Acpi = extern struct {
    install: *const fn (*Acpi, *const anyopaque, usize, *usize) callconv(cc) Status,
    uninstall: *const fn (*Acpi, usize) callconv(cc) Status,
    pub const guid align(8) = makeAcpiGuid();
    fn makeAcpiGuid() efi.Guid {
        return makeGuid(0xffe06bdd, 0x6107, 0x46a6, .{ 0x7b, 0xb2, 0x5a, 0x9c, 0x7e, 0xc5, 0x27, 0x5c });
    }
};
const makeGuid = guid;

// EFI_PCI_IO_PROTOCOL through GetLocation. Only the two reads and GetLocation
// are called. EFI status is checked before using any output.
const Pci = extern struct {
    poll_mem: usize,
    poll_io: usize,
    mem_read: *const fn (*Pci, u32, u8, u64, usize, *u32) callconv(cc) Status,
    mem_write: usize,
    io: [2]usize,
    cfg_read: *const fn (*Pci, u32, u32, usize, *u32) callconv(cc) Status,
    cfg_write: usize,
    copy: usize,
    map: usize,
    unmap: usize,
    allocate: usize,
    free: usize,
    flush: usize,
    location: *const fn (*Pci, *usize, *usize, *usize, *usize) callconv(cc) Status,
    pub const guid align(8) = makeGuid(0x4cf5b200, 0x68b8, 0x4ca5, .{ 0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a });
    fn cfg(p: *Pci, offset: u32) !u32 {
        var value: u32 = undefined;
        if (p.cfg_read(p, 2, offset, 1, &value) != .success) return error.PciRead;
        return value;
    }
    fn ggttChunk(p: *Pci, offset: u64, chunk: *[1024]u32) !void {
        if (p.mem_read(p, 2, 0, offset, chunk.len, &chunk[0]) != .success) return error.MmioRead;
    }
    fn word(p: *Pci, offset: u64) !u32 {
        var value: u32 = undefined;
        if (p.mem_read(p, 2, 0, offset, 1, &value) != .success or value == 0xffffffff) return error.MmioRead;
        return value;
    }
};

fn bcsMarkerPte(p: *Pci) !u64 {
    const offset = 0x800000 + 8 * (wire.AIR_BOOT_BCS_MARKER_VA / 4096);
    const upper = try p.word(offset + 4);
    const low = try p.word(offset);
    if (upper != try p.word(offset + 4)) return error.TranslationChanged;
    return (@as(u64, upper) << 32) | low;
}

const broadwell_eg2 = makeGuid(0x0cb4e51b, 0xa3ca, 0x4afe, .{ 0xb5, 0xb6, 0xcb, 0x38, 0x7e, 0xd1, 0xae, 0xe3 });

// Fingerprint the exact file's position-independent sequence, marker setup
// and poll code before reading its private data. No driver method is called.
fn captureBcs(bs: *Services, p: *Pci, r: *const Record, agent: Handle) !wire.struct_air_boot_bcs {
    const binding = (try bs.openProtocol(DriverBinding, agent, .{ .get_protocol = .{} })) orelse return error.NoBinding;
    const image = (try bs.openProtocol(efi.protocol.LoadedImage, binding.image, .{ .get_protocol = .{} })) orelse return error.NoImage;
    const base = @intFromPtr(image.image_base);
    if (image.image_size < 0xb149 or image.image_size > 0x100000 or base > std.math.maxInt(usize) - image.image_size or
        binding.stop != base + 0x18fe or r.aperture != 0xb0000000 or r.surface >= wire.AIR_BOOT_BCS_MARKER_VA or
        r.framebuffer_bytes > wire.AIR_BOOT_BCS_MARKER_VA - r.surface)
        return error.ForeignImage;
    var hash = std.crypto.hash.sha2.Sha256.init(.{});
    for ([_][2]usize{ .{ 0x6340, 0x63c1 }, .{ 0x66d5, 0x671f }, .{ 0x6804, 0x682d }, .{ 0x69da, 0x6a76 } }) |part|
        hash.update(image.image_base[part[0]..part[1]]);
    var expected_hash: [32]u8 = undefined;
    _ = std.fmt.hexToBytes(&expected_hash, "b8dac77cd70d356288a11f7d21609f3dc7ed44ee8af1d1bf9dbc89e95c797efd") catch unreachable;
    if (!std.mem.eql(u8, &hash.finalResult(), &expected_hash)) return error.ForeignImage;

    const sequence: *const volatile u32 = @ptrFromInt(base + 0xb08c);
    const offset: *const volatile u32 = @ptrFromInt(base + 0xb144);
    const timeouts: *const volatile u8 = @ptrFromInt(base + 0xb148);
    const expected = sequence.*;
    const failed = timeouts.*;
    if (offset.* != wire.AIR_BOOT_BCS_MARKER_VA)
        return error.ForeignMarker;
    const before = bcsMarkerPte(p) catch return error.MarkerChanged;
    if (before != wire.AIR_BOOT_BCS_MARKER_PTE) return error.ForeignMarker;
    var first: u32 = 0;
    var second: u32 = 0;
    // Apple's producer uses the second PCI I/O resource for the aperture.
    if (p.mem_read(p, 2, 1, wire.AIR_BOOT_BCS_MARKER_VA, 1, &first) != .success or
        p.mem_read(p, 2, 1, wire.AIR_BOOT_BCS_MARKER_VA, 1, &second) != .success) return error.MarkerChanged;
    const after = bcsMarkerPte(p) catch return error.MarkerChanged;
    if (after != before or offset.* != wire.AIR_BOOT_BCS_MARKER_VA or
        sequence.* != expected or timeouts.* != failed) return error.MarkerChanged;
    return .{ .pte = before, .expected = expected, .first = first, .second = second, .timeouts = failed, .status = wire.AIR_BOOT_BCS_OBSERVED, .reserved = 0 };
}
fn planeLayout(p: *Pci) !wire.struct_air_boot_plane_layout {
    return .{
        .source = try p.word(0x6001c),
        .stride = try p.word(0x70188),
        .offset = try p.word(0x701a4),
        .reserved = 0,
    };
}
fn scanoutBacking(p: *Pci, plane: u32, surface: u32, layout: wire.struct_air_boot_plane_layout) !wire.struct_air_boot_scanout {
    if (plane != @as(u32, if (air71) 0x98000400 else 0xd8000400) or surface != 0 or
        layout.source != @as(u32, if (air71) 0x055502ff else 0x059f0383) or
        layout.stride != @as(u32, if (air71) 5632 else 6144) or layout.offset != 0)
        return error.ForeignScanoutLayout;
    const base = 0x800000;
    const first = try p.word(base);
    const bytes = (scanout_pages - 1) * 4096;
    if (first <= 1 or first & 4095 != 1 or first > std.math.maxInt(u32) - bytes)
        return error.ForeignScanoutBacking;
    for (0..scanout_pages) |i| {
        const offset = base + 8 * @as(u64, i);
        const high = try p.word(offset + 4);
        const low = try p.word(offset);
        if (high != 0 or low != first + 4096 * @as(u64, i) or try p.word(offset + 4) != high)
            return error.ScanoutBackingChanged;
    }
    return .{ .first_pte = first, .pages = scanout_pages, .reserved = 0 };
}
const early = @hasField(Record, "seed_entries");

// Leave the Apple driver bound. Its stop callback can remove the live GGTT.
fn seedSnapshot(p: anytype, r: *Record) !void {
    if (r.seed_passes >= 2 or r.mmio != 0xc0000000 or r.aperture != 0xb0000000 or
        try p.cfg(0x10) != 0xc0000004 or try p.cfg(0x14) != 0 or
        try p.cfg(0x18) != 0xb000000c or try p.cfg(0x1c) != 0 or
        (try p.cfg(4)) & 0xffff != 7) return error.SeedDecode;
    for (&r.seed_entries, 0..) |*entry, i| {
        const offset = 0x800000 + 8 * (12352 + @as(u64, i));
        const high = try p.word(offset + 4);
        const low = try p.word(offset);
        if (high != 0 or try p.word(offset + 4) != high or low != 0x8f041001 + 4096 * @as(u64, i) or
            (r.seed_passes != 0 and entry.* != low)) return error.SeedTranslation;
        entry.* = low;
    }
    if ((try p.cfg(4)) & 0xffff != 7) return error.SeedDecode;
    r.seed_command = 7;
    r.seed_passes += 1;
}

fn snapshot(p: *Pci, r: *Record) !void {
    const plane = try p.word(0x70180);
    const surface = try p.word(0x701ac);
    if (plane & (1 << 31) == 0 or surface & 4095 != 0 or ((try p.word(0x7019c)) & ~@as(u32, 8)) != surface)
        return error.PlaneChanged;
    const layout = try planeLayout(p);
    if (layout.source & ~@as(u32, 0x1fff0fff) != 0 or layout.stride == 0 or layout.offset != 0)
        return error.ForeignPlaneLayout;
    if (r.plane != 0 and (r.plane != plane or r.surface != surface or !std.meta.eql(r.layout, layout)))
        return error.PlaneChanged;
    const scanout = try scanoutBacking(p, plane, surface, layout);
    if (early) try seedSnapshot(p, r);
    if (r.scanout.pages != 0 and !std.meta.eql(r.scanout, scanout)) return error.ScanoutBackingChanged;
    for (0..wire.AIR_BOOT_PAGES) |i| {
        const offset = 0x800000 + 8 * (wire.AIR_BOOT_SLOT + i);
        const hi = try p.word(offset + 4);
        const value = (@as(u64, hi) << 32) | (try p.word(offset));
        if (hi != try p.word(offset + 4) or value & 1 == 0 or (r.plane != 0 and r.entries[i] != value))
            return error.TranslationChanged;
        r.entries[i] = value;
    }
    if (!std.meta.eql(try planeLayout(p), layout) or (try p.word(0x70180)) != plane or (try p.word(0x701ac)) != surface or
        ((try p.word(0x7019c)) & ~@as(u32, 8)) != surface) return error.PlaneChanged;
    r.plane = plane;
    r.surface = surface;
    r.layout = layout;
    r.scanout = scanout;
}
const DriverBinding = extern struct {
    supported: usize,
    start: usize,
    stop: usize,
    version: u32,
    image: Handle,
    binding: Handle,
    pub const guid align(8) = makeGuid(0x18a031ab, 0xb443, 0x4d1a, .{ 0xa5, 0xc0, 0x0c, 0x09, 0x26, 0x1e, 0x9f, 0x71 });
};
fn driverFile(bs: *Services, agent: Handle) ?[16]u8 {
    const binding = bs.openProtocol(DriverBinding, agent, .{ .get_protocol = .{} }) catch null;
    const image = (bs.openProtocol(efi.protocol.LoadedImage, if (binding) |b| b.image else agent, .{ .get_protocol = .{} }) catch null) orelse return null;
    var node = image.file_path;
    var bytes: usize = 0;
    while (bytes < 4096 and node.type != .end) {
        const length = node.length;
        if (length < 4 or length > 4096 - bytes) return null;
        const data: [*]const u8 = @ptrCast(node);
        if (node.type == .media and node.subtype == 6 and length == 20) return data[4..20].*;
        bytes += length;
        node = @ptrFromInt(@intFromPtr(node) + length);
    }
    return null;
}
// The console handle may be a console splitter. Match a GOP on the active
// surface by physical address rather than treating the first GOP as primary.
const Handles = struct {
    items: [16]?Handle = .{null} ** 16,
    count: usize = 0,

    fn add(self: *Handles, handle: ?Handle) void {
        if (self.count < self.items.len) self.items[self.count] = handle;
        self.count += 1;
    }
};
pub fn framebuffer(bs: *Services, r: *Record) !Handles {
    var active = Handles{};
    const Gop = efi.protocol.GraphicsOutput;
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &Gop.guid })) orelse return error.NoGop;
    defer bs.freePool(@ptrCast(handles.ptr)) catch {};
    for (handles) |handle| {
        const g = (try bs.openProtocol(Gop, handle, .{ .get_protocol = .{} })) orelse continue;
        const base = g.mode.frame_buffer_base;
        const size = g.mode.frame_buffer_size;
        if (base < r.aperture or base - r.aperture != r.surface or size == 0 or
            g.mode.info.pixel_format == .blt_only) continue;
        if (r.framebuffer_bytes != 0 and r.framebuffer_bytes != size) return error.ConflictingGop;
        active.add(handle);
        r.framebuffer = base;
        r.framebuffer_bytes = size;
    }
    if (active.count == 0) return error.NoGop;
    return active;
}
// Query the controller's protocol-open database. Never call the private
// interface or disconnect a driver from the active display.
pub const Eg2Device = extern struct {
    unused: u8,
    pub const guid align(8) = makeGuid(0x53cfeb0d, 0x9b9e, 0x4d0a, .{ 0x90, 0xb6, 0x02, 0x4a, 0x79, 0x90, 0x6a, 0x58 });
};
const core_eg2 = makeGuid(0x4ddeafa4, 0xf480, 0x4b9d, .{ 0x88, 0x9b, 0x1e, 0x3a, 0xe6, 0x60, 0x5b, 0xd6 });
// Bit N refers to the Nth BY_CHILD_CONTROLLER record in this boot only.
const Panel = struct {
    gops: u16 = 0,
    matches: u16 = 0,
    path_hash: u64 = 0,
    adr: ?u32 = null,

    fn identify(self: *Panel, bs: *Services, child: Handle) !void {
        var node = (try bs.openProtocol(efi.protocol.DevicePath, child, .{ .get_protocol = .{} })) orelse return;
        var remaining: usize = 4096;
        var hash = std.hash.Fnv1a_64.init();
        while (remaining >= 4) {
            const length = node.length;
            if (length < 4 or length > remaining) break;
            const raw: [*]const u8 = @ptrCast(node);
            hash.update(raw[0..length]);
            if (node.type == .acpi and node.subtype == 3 and length >= 8) {
                self.adr = std.mem.readInt(u32, raw[4..8], .little);
            }
            if (node.type == .end and node.subtype == 0xff and length == 4) {
                self.path_hash = hash.final();
                return;
            }
            remaining -= length;
            node = @ptrFromInt(@intFromPtr(node) + length);
        }
        return error.MalformedChildPath;
    }

    fn inspect(self: *Panel, bs: *Services, child: Handle, index: usize, base: u64, size: u64) !void {
        if (index >= 16) return error.TooManyChildren;
        const gop = (try bs.openProtocol(efi.protocol.GraphicsOutput, child, .{ .get_protocol = .{} })) orelse return;
        const bit = @as(u16, 1) << @intCast(index);
        self.gops |= bit;
        if (size == 0 or gop.mode.info.pixel_format == .blt_only or
            gop.mode.frame_buffer_base != base or gop.mode.frame_buffer_size != size) return;
        self.matches |= bit;
        if (self.matches == bit) {
            try self.identify(bs, child);
        } else {
            self.path_hash = 0;
            self.adr = null;
        }
    }
};

// Append the paths themselves. The collector can compare complete UEFI nodes,
// including distinct instances of the firmware ConOut variable.
const path_limit = 4096;
const route_header = 10;
var route_bytes: [route_header + 34 * (4 + path_limit)]u8 = undefined;

fn devicePath(bs: *Services, handle: Handle) !?[]const u8 {
    const path = (try bs.openProtocol(efi.protocol.DevicePath, handle, .{ .get_protocol = .{} })) orelse return null;
    const start: [*]const u8 = @ptrCast(path);
    var pos: usize = 0;
    while (pos + 4 <= path_limit) {
        const node = start + pos;
        const len = std.mem.readInt(u16, node[2..4], .little);
        if (len < 4 or len > path_limit - pos) break;
        pos += len;
        if (node[0] == 0x7f) {
            if (len != 4) break;
            if (node[1] == 0xff) return start[0..pos];
            if (node[1] != 1) break;
        }
    }
    return error.MalformedDevicePath;
}

const RouteWriter = struct {
    pos: usize = route_header,
    // These identifiers compare handle identity only within this receipt.
    handles: [33]Handle = undefined,
    used: usize = 0,
    rows: [34]struct { id: u8, state: u8, bytes: []const u8 } = undefined,
    count: usize = 0,

    fn row(self: *RouteWriter, id: u8, state: u8, path: []const u8) void {
        const dst = route_bytes[self.pos..];
        dst[0] = id;
        dst[1] = state;
        std.mem.writeInt(u16, dst[2..4], @intCast(path.len), .little);
        @memcpy(dst[4..][0..path.len], path);
        self.rows[self.count] = .{ .id = id, .state = state, .bytes = dst[4..][0..path.len] };
        self.count += 1;
        self.pos += 4 + path.len;
    }

    fn handlePath(self: *RouteWriter, bs: *Services, handle: ?Handle) void {
        const h = handle orelse return self.row(0, 1, "");
        const i = std.mem.indexOfScalar(Handle, self.handles[0..self.used], h) orelse index: {
            self.handles[self.used] = h;
            self.used += 1;
            break :index self.used - 1;
        };
        const id: u8 = @intCast(i + 1);
        const path = devicePath(bs, h) catch return self.row(id, 2, "");
        if (path) |bytes| self.row(id, 0, bytes) else self.row(id, 1, "");
    }
};

// ConOut can contain several instances. Compare at node boundaries and
// consume the entire variable before accepting even the first match.
fn consoleMatches(console: []const u8, active: []const u8) bool {
    const end = [_]u8{ 0x7f, 0xff, 4, 0 };
    if (active.len <= 4 or !std.mem.endsWith(u8, active, &end)) return false;
    var begin: usize = 0;
    var pos: usize = 0;
    var matches: usize = 0;
    while (pos + 4 <= console.len) {
        const bytes = console[pos..];
        const n = std.mem.readInt(u16, bytes[2..4], .little);
        if (n < 4 or n > bytes.len) return false;
        if (bytes[0] == 0x7f) {
            if (n != 4 or pos == begin) return false;
            if (std.mem.eql(u8, console[begin..pos], active[0 .. active.len - 4])) matches += 1;
            if (bytes[1] == 0xff) return matches == 1 and pos + n == console.len;
            if (bytes[1] != 1) return false;
            begin = pos + n;
        }
        pos += n;
    }
    return false;
}

fn singlePath(bytes: []const u8) bool {
    var pos: usize = 0;
    while (pos + 4 <= bytes.len) {
        const node = bytes[pos..];
        const len = std.mem.readInt(u16, node[2..4], .little);
        if (len < 4 or len > node.len) return false;
        if (node[0] == 0x7f) return pos != 0 and node[1] == 0xff and len == 4 and len == node.len;
        pos += len;
    }
    return false;
}

fn selectBranch(w: *const RouteWriter, gops: usize, children: usize, crc: u32) u64 {
    const console = w.rows[0];
    if (console.state != 0) return 0;
    var selected: usize = 0;
    for (w.rows[2..][0..gops], 1..) |g, i| {
        // Console splitters can supply the same framebuffer without a path.
        if (g.state == 1 and g.id == w.rows[1].id) continue;
        if (g.state != 0 or !singlePath(g.bytes)) return 0;
        if (consoleMatches(console.bytes, g.bytes)) {
            if (selected != 0) return 0;
            selected = i;
        }
    }
    if (selected == 0) return 0;
    const active = w.rows[1 + selected].bytes;
    var child: usize = 0;
    for (w.rows[2 + gops ..][0..children], 1..) |c, i| {
        if (c.state != 0 or !singlePath(c.bytes)) return 0;
        const prefix = c.bytes[0 .. c.bytes.len - 4];
        if (std.mem.startsWith(u8, active[0 .. active.len - 4], prefix)) {
            if (child != 0) return 0;
            child = i;
        }
    }
    return if (child == 0) 0 else (@as(u64, crc) << 32) | (selected << 8) | child;
}

test "select by console instance and unique child path in this enumeration" {
    const pci = [_]u8{ 1, 1, 6, 0, 0, 2 };
    const vendor = [_]u8{ 3, 10, 20, 0 } ++ ([_]u8{0} ** 16);
    const other = [_]u8{ 1, 1, 6, 0, 0, 3 };
    const end = [_]u8{ 0x7f, 0xff, 4, 0 };
    const split = [_]u8{ 0x7f, 1, 4, 0 };
    const active = pci ++ vendor ++ end;
    var w = RouteWriter{};
    w.row(0, 0, &(other ++ split ++ active));
    w.row(1, 1, "");
    w.row(1, 1, "");
    w.row(2, 0, &active);
    w.row(3, 0, &(other ++ end));
    w.row(4, 0, &(pci ++ end));
    try std.testing.expectEqual(@as(u64, 0x5500000202), selectBranch(&w, 2, 2, 0x55));
    std.mem.swap(@TypeOf(w.rows[4]), &w.rows[4], &w.rows[5]);
    try std.testing.expectEqual(@as(u64, 0x5500000201), selectBranch(&w, 2, 2, 0x55));
    w.rows[5] = w.rows[4];
    try std.testing.expectEqual(@as(u64, 0), selectBranch(&w, 2, 2, 0x55));
    w.rows[5].state = 1;
    try std.testing.expectEqual(@as(u64, 0), selectBranch(&w, 2, 2, 0x55));
    w.rows[5].state = 0;
    w.rows[5].bytes = &(other ++ end);
    w.rows[2] = w.rows[3];
    try std.testing.expectEqual(@as(u64, 0), selectBranch(&w, 2, 2, 0x55));
}

fn routes(bs: *Services, active: Handles, children: Handles, branch: *u64) ?[]const u8 {
    if (active.count == 0 or active.count > active.items.len or children.count > children.items.len) return null;
    var writer = RouteWriter{};
    @memcpy(route_bytes[0..4], "GOP1");
    route_bytes[8] = @intCast(active.count);
    route_bytes[9] = @intCast(children.count);
    var console: [path_limit]u8 = undefined;
    const result = efi.system_table.runtime_services.getVariable(std.unicode.utf8ToUtf16LeStringLiteral("ConOut"), &efi.tables.global_variable, &console);
    if (result) |found| {
        if (found) |value| writer.row(0, 0, value[0]) else writer.row(0, 1, "");
    } else |_| writer.row(0, 2, "");
    writer.handlePath(bs, efi.system_table.console_out_handle);
    for (active.items[0..active.count]) |h| writer.handlePath(bs, h);
    for (children.items[0..children.count]) |h| writer.handlePath(bs, h);
    const crc = std.hash.Crc32.hash(route_bytes[8..writer.pos]);
    std.mem.writeInt(u32, route_bytes[4..8], crc, .little);
    branch.* = selectBranch(&writer, active.count, children.count, crc);
    return route_bytes[0..writer.pos];
}

pub const Eg2Clients = struct {
    state: enum { observed, absent, unavailable } = .observed,
    entries: usize = 0,
    drivers: usize = 0,
    core_drivers: usize = 0,
    children: usize = 0,
    exclusive: usize = 0,
    panel: ?Panel = .{},
    paths: ?[]const u8 = null,
    branch: u64 = 0,
    selected_gop: ?Handle = null,
    selected_child: ?Handle = null,
    core_agent: ?Handle = null,
};
pub fn eg2Clients(bs: *Services, handle: Handle, base: u64, size: u64, active: ?Handles) !Eg2Clients {
    var children = Handles{};
    const opens = (try bs.openProtocolInformation(handle, Eg2Device)) orelse return error.ProtocolUnavailable;
    defer if (opens.len != 0) bs.freePool(@ptrCast(opens.ptr)) catch {};
    if (opens.len > 0xffff) return error.TooManyClients;
    var result: Eg2Clients = .{ .entries = opens.len };
    for (opens) |op| {
        const bits = @intFromEnum(op.attributes);
        if (bits & 16 != 0) {
            result.drivers += 1;
            if (op.agent_handle) |agent| {
                if (driverFile(bs, agent)) |id| {
                    if (core_eg2.eql(@bitCast(id))) {
                        result.core_drivers += 1;
                        result.core_agent = agent;
                    }
                }
            }
        }
        if (bits & 8 != 0) {
            if (result.panel) |*panel| {
                if (op.controller_handle) |child| {
                    panel.inspect(bs, child, result.children, base, size) catch {
                        result.panel = null;
                    };
                } else result.panel = null;
            }
            children.add(op.controller_handle);
            result.children += 1;
        }
        if (bits & 32 != 0) result.exclusive += 1;
    }
    if (active) |gops| {
        result.paths = routes(bs, gops, children, &result.branch);
        if (result.branch != 0) {
            result.selected_gop = gops.items[((result.branch >> 8) & 255) - 1];
            result.selected_child = children.items[(result.branch & 255) - 1];
        }
    }
    return result;
}
pub fn confirmBranch(bs: *Services, controller: Handle, r: *Record, first: Eg2Clients) !Eg2Clients {
    if (first.branch == 0) return first;
    const original = first.paths orelse return error.NoOriginalRoutes;
    const saved = try bs.allocatePool(.loader_data, original.len);
    defer bs.freePool(saved.ptr) catch {};
    @memcpy(saved, original);
    const active = try framebuffer(bs, r);
    const checked = try eg2Clients(bs, controller, r.framebuffer, r.framebuffer_bytes, active);
    if (checked.branch != first.branch or checked.selected_gop != first.selected_gop or
        checked.selected_child != first.selected_child or checked.core_agent != first.core_agent or
        checked.core_drivers != first.core_drivers or
        !std.mem.eql(u8, saved, checked.paths orelse return error.NoClosingRoutes)) return error.DisplayBranchChanged;
    return checked;
}

fn handleProtocols(bs: *Services, r: *Record, role: usize, handle: ?Handle) void {
    const h = handle orelse return;
    const ids = bs.protocolsPerHandle(h) catch return;
    defer bs.freePool(@ptrCast(ids.ptr)) catch {};
    if (ids.len == 0 or ids.len > r.handle_protocol_ids[role].len) return;
    for (ids, 0..) |id, i|
        for (ids[0..i]) |other| if (id.eql(other.*)) return;
    for (ids, 0..) |id, i| r.handle_protocol_ids[role][i] = @bitCast(id.*);
    r.protocol_counts[role] = @intCast(ids.len);
}

pub fn captureBranchProtocols(bs: *Services, r: *Record, c: Eg2Clients, pci_agent: ?Handle) void {
    if (c.branch == 0) return;
    handleProtocols(bs, r, wire.AIR_BOOT_GOP, c.selected_gop);
    handleProtocols(bs, r, wire.AIR_BOOT_GOP_CHILD, c.selected_child);
    if (r.driver_opens == 1) handleProtocols(bs, r, wire.AIR_BOOT_PCI_DRIVER, pci_agent);
    if (c.core_drivers == 1) handleProtocols(bs, r, wire.AIR_BOOT_EG2_DRIVER, c.core_agent);
}

// Use the same bare-metal CPU whitelist as the kernel before RDMSR.
// Equality covers this boot CPU's samples only. It never excludes SMM.
const CpuSample = struct {
    id: u32,
    count: u32,

    fn matches(self: CpuSample, r: *const Record) bool {
        return self.id == r.seed_cpu and self.count == r.seed_smi;
    }

    fn read() ?CpuSample {
        if (@import("builtin").is_test) return null;
        var a: u32 = undefined;
        var b: u32 = undefined;
        var c: u32 = undefined;
        var d: u32 = undefined;
        for (0..2) |leaf| {
            asm volatile ("cpuid"
                : [_] "={eax}" (a),
                  [_] "={ebx}" (b),
                  [_] "={ecx}" (c),
                  [_] "={edx}" (d),
                : [_] "{eax}" (@as(u32, @intCast(leaf))),
                  [_] "{ecx}" (@as(u32, 0)),
                : .{ .memory = true });
            if (leaf == 0 and (a < 1 or b != 0x756e6547 or d != 0x49656e69 or c != 0x6c65746e)) return null;
        }
        if (a != 0x306d4 or d & 32 == 0 or c >> 31 != 0) return null;
        asm volatile ("lfence; rdmsr; lfence"
            : [_] "={eax}" (a),
              [_] "={edx}" (d),
            : [_] "{ecx}" (@as(u32, 0x34)),
            : .{ .memory = true });
        return .{ .id = b >> 24, .count = a };
    }
};

fn sameBootCpu(r: *const Record) bool {
    const sample = CpuSample.read() orelse return false;
    return sample.matches(r);
}

// The early allocation must not be named by any present translation,
// including GPU-only offsets beyond the aperture. Never read target RAM.
fn disjointChunk(words: []const u32, ram: u64) bool {
    if (words.len == 0 or words.len % 2 != 0 or ram & 4095 != 0 or ram < 0x100000 or
        ram > 0x8b800000 - wire.AIR_HANDOFF_FRAMES * 4096) return false;
    for (0..words.len / 2) |i| {
        const low = words[2 * i];
        const high = words[2 * i + 1];
        if (low & 1 == 0) continue;
        if (high > 0x7f) return false;
        const pa = (@as(u64, high) << 32) | (low & 0xfffff000);
        if (pa >= ram and pa - ram < wire.AIR_HANDOFF_FRAMES * 4096) return false;
    }
    return true;
}

fn surveyGgtt(p: anytype, r: *Record) !void {
    if (r.ggtt_surveys >= 2 or r.seed_passes != r.ggtt_surveys + 1 or
        (try p.cfg(0x50)) & 0xffff != 0x2c1) return error.ForeignGgtt;
    var chunk: [1024]u32 = undefined;
    for (0..2048) |i| {
        try p.ggttChunk(0x800000 + i * 4096, &chunk);
        if (!disjointChunk(&chunk, r.ram)) return error.AliasedRam;
    }
    if (try p.cfg(0x10) != 0xc0000004 or try p.cfg(0x14) != 0 or
        (try p.cfg(4)) & 0xffff != 7 or (try p.cfg(0x50)) & 0xffff != 0x2c1)
        return error.ForeignGgtt;
    r.ggtt_surveys += 1;
}

fn capture(bs: *Services, r: *Record, clients: *?Eg2Clients) !void {
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &Pci.guid })) orelse return;
    defer bs.freePool(@ptrCast(handles.ptr)) catch {};
    for (handles) |handle| {
        const p = (try bs.openProtocol(Pci, handle, .{ .get_protocol = .{} })) orelse continue;
        var seg: usize = 0;
        var bus: usize = 0;
        var dev: usize = 0;
        var func: usize = 0;
        if (p.location(p, &seg, &bus, &dev, &func) != .success or seg != 0 or bus != 0 or dev != 2 or func != 0) continue;
        if (try p.cfg(0) != 0x16268086 or try p.cfg(0x2c) != subsystem) continue;
        r.state = wire.AIR_BOOT_PROBING;
        r.step = 1;
        r.pci_id = try p.cfg(0);
        r.subsystem = try p.cfg(0x2c);
        if ((try p.cfg(4)) & 2 == 0) return error.DecodeClosed;
        const bar = try p.cfg(0x10);
        const ap = try p.cfg(0x18);
        if (bar & 7 != 4 or ap & 7 != 4) return error.WrongBar;
        r.mmio = (@as(u64, try p.cfg(0x14)) << 32) | (bar & 0xfffffff0);
        r.aperture = (@as(u64, try p.cfg(0x1c)) << 32) | (ap & 0xfffffff0);
        r.step = 2;
        var driver_agent: ?Handle = null;
        if (try bs.openProtocolInformation(handle, Pci)) |opens| {
            defer bs.freePool(@ptrCast(opens.ptr)) catch {};
            for (opens) |op| {
                const bits = @intFromEnum(op.attributes);
                if (bits & 16 != 0) {
                    r.driver_opens += 1;
                    if (op.agent_handle) |agent| {
                        driver_agent = agent;
                        if (driverFile(bs, agent)) |id| {
                            if (r.firmware_files == r.driver_file_ids.len) return error.TooManyDrivers;
                            r.driver_file_ids[r.firmware_files] = id;
                            r.firmware_files += 1;
                        }
                    }
                }
                if (bits & 8 != 0) r.child_opens += 1;
            }
        }
        const ids = try bs.protocolsPerHandle(handle);
        defer bs.freePool(@ptrCast(ids.ptr)) catch {};
        if (ids.len > r.protocol_ids.len) return error.TooManyProtocols;
        for (ids, 0..) |id, i| r.protocol_ids[i] = @bitCast(id.*);
        r.protocols = @intCast(ids.len);
        r.step = 3;
        if (early) {
            const sample = CpuSample.read() orelse return error.UnsupportedCpu;
            r.seed_cpu = sample.id;
            r.seed_smi = sample.count;
        }
        try snapshot(p, r);
        if (early) try surveyGgtt(p, r);
        r.step = 4;
        const active = try framebuffer(bs, r);
        clients.* = .{ .state = .absent };
        for (ids) |id| {
            if (Eg2Device.guid.eql(id.*)) clients.* = eg2Clients(bs, handle, r.framebuffer, r.framebuffer_bytes, active) catch .{ .state = .unavailable };
        }
        if (clients.*) |first| clients.* = try confirmBranch(bs, handle, r, first);
        if (clients.*) |c| captureBranchProtocols(bs, r, c, driver_agent);
        if (clients.*) |c| if (c.branch != 0 and r.driver_opens == 1 and r.firmware_files == 1 and
            std.mem.eql(u8, &r.driver_file_ids[0], std.mem.asBytes(&broadwell_eg2)))
        {
            if (driver_agent) |agent| {
                r.bcs = captureBcs(bs, p, r, agent) catch |err| failure: {
                    var marker = std.mem.zeroes(wire.struct_air_boot_bcs);
                    marker.status = switch (err) {
                        error.ForeignMarker => wire.AIR_BOOT_BCS_MAPPING,
                        error.MarkerChanged => wire.AIR_BOOT_BCS_SAMPLE,
                        else => wire.AIR_BOOT_BCS_IMAGE,
                    };
                    break :failure marker;
                };
            }
        };
        try snapshot(p, r);
        if (early) try surveyGgtt(p, r);
        if (early and !sameBootCpu(r)) return error.FirmwareActivity;
        r.step = 5;
        if (r.framebuffer < r.aperture or r.framebuffer - r.aperture != r.surface or r.framebuffer_bytes == 0 or
            r.surface >= wire.AIR_BOOT_SLOT * 4096 or r.framebuffer_bytes > wire.AIR_BOOT_SLOT * 4096 - r.surface)
            return error.ForeignFramebuffer;
        r.step = 6;
        r.state = wire.AIR_BOOT_CAPTURED;
        return;
    }
}
const File = efi.protocol.File;
fn openTrace(bs: *Services) !*File {
    const image = (try bs.openProtocol(efi.protocol.LoadedImage, efi.handle, .{ .get_protocol = .{} })) orelse return error.NoImage;
    const fs = (try bs.openProtocol(efi.protocol.SimpleFileSystem, image.device_handle orelse return error.NoDevice, .{ .get_protocol = .{} })) orelse return error.NoFs;
    const root = try fs.openVolume();
    defer root.close() catch {};
    const path = std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\srvros\\AIRBOOT.LOG");
    const file = try root.open(path, .read_write, .{});
    errdefer file.close() catch {};
    var data: [513]u8 = undefined;
    const prefix = "SRVR-AIR-EFI-V1 ";
    if (try file.read(&data) != 512 or !std.mem.startsWith(u8, &data, prefix)) return error.InvalidSeed;
    const id = data[prefix.len..][0..34];
    if (id[16] != ' ' or id[33] != '\n') return error.InvalidSeed;
    for (id, 0..) |c, i| {
        if (i != 16 and i != 33 and !(std.ascii.isDigit(c) or (c >= 'a' and c <= 'f'))) return error.InvalidSeed;
    }
    if (!std.mem.allEqual(u8, data[prefix.len + 34 .. 512], 0)) return error.UsedSeed;
    return file;
}
const Phase = enum(u8) { entered = 1, capture, locate, allocate, install };
const PeerPhase = enum { entered, display, topology, incumbent, tables, recheck, clone, publish };
const peer_root = @import("peer_root.zig");
const PeerSamples = struct {
    initial: peer_root.RegisterSample = .{},
    closing: peer_root.RegisterSample = .{},
    initial_audit: ?peer_root.AuditSample = null,
    closing_audit: ?peer_root.AuditSample = null,
    clone: ?peer_root.Clone = null,
};

fn markPeerBlock(file: ?*File, offset: u64, block: []const u8) void {
    const f = file orelse return;
    f.setPosition(offset) catch return;
    if ((f.write(block) catch return) == block.len) f.flush() catch {};
}

fn markPeerAudit(file: ?*File, summary_offset: u64, descriptor_offset: u64, sample: ?peer_root.AuditSample) void {
    const observed = sample orelse return;
    markPeerBlock(file, summary_offset, std.mem.asBytes(&observed.result.summary));
    if (observed.descriptor) |*descriptor| markPeerBlock(file, descriptor_offset, std.mem.asBytes(descriptor));
}

fn markPeer(file: ?*File, phase: PeerPhase, outcome: []const u8) void {
    const f = file orelse return;
    var block = [_]u8{0} ** 64;
    _ = std.fmt.bufPrint(&block, "{s} {s}\n", .{ @tagName(phase), outcome }) catch return;
    f.setPosition(if (phase == .entered) 64 else 128) catch return;
    if ((f.write(&block) catch return) == block.len) f.flush() catch {};
}

fn mark(file: ?*File, phase: Phase, value: u64) void {
    const f = file orelse return;
    var block = [_]u8{0} ** 64;
    _ = std.fmt.bufPrint(&block, "{s} {x:0>16}\n", .{ @tagName(phase), value }) catch return;
    f.setPosition(@as(u64, @intFromEnum(phase)) * 64) catch return;
    if ((f.write(&block) catch return) == block.len) f.flush() catch {};
}
const config_guid: efi.Guid align(8) = @bitCast([2]u64{ wire.AIR_BOOT_GUID_LO, wire.AIR_BOOT_GUID_HI });

fn markClients(f: *File, c: Eg2Clients, captured: bool) void {
    var block = [_]u8{0} ** 64;
    _ = switch (c.state) {
        .observed => std.fmt.bufPrint(&block, "eg2-open {d} {d} {d} {d} {d}\n", .{
            c.entries, c.drivers, c.core_drivers, c.children, c.exclusive,
        }),
        else => std.fmt.bufPrint(&block, "eg2-{s}\n", .{@tagName(c.state)}),
    } catch return;
    f.setPosition(384) catch return;
    if ((f.write(&block) catch return) != block.len) return;
    f.flush() catch return;
    if (c.state != .observed or !captured) return;
    @memset(&block, 0);
    if (c.panel) |p| {
        _ = std.fmt.bufPrint(&block, "panel {x:0>4} {x:0>4} {x:0>16} {d} {x:0>8}\n", .{ p.gops, p.matches, p.path_hash, @intFromBool(p.adr != null), p.adr orelse 0 }) catch return;
    } else {
        @memcpy(block[0.."panel-unavailable\n".len], "panel-unavailable\n");
    }
    f.setPosition(448) catch return;
    if ((f.write(&block) catch return) != block.len) return;
    if (c.paths) |data| {
        if ((f.write(data) catch return) != data.len) return;
    }
    f.flush() catch {};
}

fn survey(bs: *Services, file: ?*File, comptime captureRecord: anytype, r: *Record) void {
    var clients: ?Eg2Clients = null;
    var refusal: ?anyerror = null;
    captureRecord(bs, r, &clients) catch |err| {
        refusal = err;
        r.state = wire.AIR_BOOT_PROBING;
        if (early) {
            r.seed_command = 0;
            r.seed_passes = 0;
            r.ggtt_surveys = 0;
            @memset(&r.seed_entries, 0);
        }
        @memset(&r.protocol_counts, 0);
        r.bcs = std.mem.zeroes(wire.struct_air_boot_bcs);
        r.layout = std.mem.zeroes(wire.struct_air_boot_plane_layout);
        r.scanout = std.mem.zeroes(wire.struct_air_boot_scanout);
    };
    if (clients) |c| {
        if (r.state == wire.AIR_BOOT_CAPTURED) r.display_branch = c.branch;
    }
    // Ownership of this firmware-described private buffer crosses ExitBootServices.
    // Its pages stay reserved for this boot even if the GPU declines admission.
    mark(file, .capture, (@as(u64, r.state) << 32) | r.step);
    // The early helper abandons the record on failure. Leave the exact
    // error in the pre-seeded trace, outside the GPU admission record.
    if (early) {
        if (refusal) |err| {
            const f = file orelse return;
            var block = [_]u8{0} ** 64;
            _ = std.fmt.bufPrint(&block, "refused {s}\n", .{@errorName(err)}) catch return;
            f.setPosition(384) catch return;
            if ((f.write(&block) catch return) == block.len) f.flush() catch {};
            return;
        }
    }
    if (clients) |c| if (file) |f| markClients(f, c, r.state == wire.AIR_BOOT_CAPTURED);
}

fn publish(bs: *Services, file: ?*File, comptime captureRecord: anytype) Status {
    var r = std.mem.zeroes(Record);
    r.signature = "OEMG".*;
    r.length = @sizeOf(Record);
    r.revision = 1;
    r.oem = "SRVROS".*;
    r.table_id = "BDWBOOT1".*;
    r.oem_revision = if (early) 10 else 6;
    r.first = wire.AIR_BOOT_SLOT;
    if (!early) survey(bs, file, captureRecord, &r);
    var interface: ?*const anyopaque = null;
    const locate = bs._locateProtocol(&Acpi.guid, null, &interface);
    mark(file, .locate, @intFromEnum(locate));
    if (locate != .success and locate != .not_found) return locate;
    const use_config = locate == .not_found;
    const st = efi.system_table;
    if (st.number_of_table_entries > 1024) return .out_of_resources;
    for (st.configuration_table[0..st.number_of_table_entries]) |table| {
        if (config_guid.eql(table.vendor_guid)) return .already_started;
    }
    // The fallback record needs its own persistent page. InstallConfigurationTable
    // retains the pointer, whereas the ACPI protocol copies its input.
    const count: usize = wire.AIR_HANDOFF_FRAMES + @as(usize, @intFromBool(use_config));
    var address: [*]align(4096) efi.Page = @ptrFromInt(if (early) 0x8b7ff000 else 0xfffff000);
    const alloc = bs._allocatePages(.max_address, .acpi_memory_nvs, count, &address);
    mark(file, .allocate, @intFromEnum(alloc));
    if (alloc != .success) return alloc;
    const pages = address[0..wire.AIR_HANDOFF_FRAMES];
    r.ram = @intFromPtr(pages.ptr);
    if (early) {
        r.render_frames = wire.AIR_RENDER_FRAMES;
        survey(bs, file, captureRecord, &r);
        if (r.state == wire.AIR_BOOT_PROBING or r.ram < 0x100000 or r.ram > 0x8b800000 - count * 4096) {
            bs.freePages(address[0..count]) catch {};
            return .aborted;
        }
    }
    for (pages, 0..) |*page, i| {
        @memset(page, 0);
        std.mem.writeInt(u64, page[0..8], wire.AIR_BOOT_MARKER ^ r.ram ^ i, .little);
    }
    var sum: u8 = 0;
    for (std.mem.asBytes(&r)) |b| sum +%= b;
    r.checksum = 0 -% sum;
    const installed = if (use_config) blk: {
        const metadata = &address[wire.AIR_HANDOFF_FRAMES];
        @memset(metadata, 0);
        metadata[0..@sizeOf(Record)].* = std.mem.asBytes(&r).*;
        break :blk bs._installConfigurationTable(&config_guid, metadata);
    } else blk: {
        const acpi: *Acpi = @ptrCast(@alignCast(@constCast(interface orelse {
            bs.freePages(address[0..count]) catch {};
            return .device_error;
        })));
        var key: usize = 0;
        break :blk acpi.install(acpi, &r, @sizeOf(Record), &key);
    };
    mark(file, .install, @intFromEnum(installed));
    if (installed != .success) bs.freePages(address[0..count]) catch {};
    if (early and installed == .success) exit_owner = .{ .record = r, .pages = address };
    return installed;
}
pub fn run(comptime captureRecord: anytype) Status {
    const bs = efi.system_table.boot_services orelse return .unsupported;
    const trace = openTrace(bs) catch null;
    defer if (trace) |f| f.close() catch {};
    mark(trace, .entered, 0);
    return publish(bs, trace, captureRecord);
}

const PeerDisplay = struct {
    branch: u64,
    gop: Handle,
    child: Handle,
    routes: u64,
};

fn peerCapture(bs: *Services, r: *Record) !PeerDisplay {
    var clients: ?Eg2Clients = null;
    try capture(bs, r, &clients);
    const selected = clients orelse return error.MissingDisplayBranch;
    if (r.state != wire.AIR_BOOT_CAPTURED or r.step != 6 or selected.branch == 0 or r.mmio != 0xc0000000 or
        r.aperture != 0xb0000000 or r.driver_opens != 1 or r.firmware_files != 1 or
        !std.mem.eql(u8, &r.driver_file_ids[0], std.mem.asBytes(&broadwell_eg2))) return error.ForeignDisplay;
    return .{
        .branch = selected.branch,
        .gop = selected.selected_gop orelse return error.MissingDisplayBranch,
        .child = selected.selected_child orelse return error.MissingDisplayBranch,
        .routes = std.hash.Fnv1a_64.hash(selected.paths orelse return error.MissingDisplayBranch),
    };
}

fn preparePeerRoot(bs: *Services, phase: *PeerPhase, samples: *PeerSamples) !void {
    var before = std.mem.zeroes(Record);
    const branch = try peerCapture(bs, &before);
    phase.* = .topology;
    try peer_root.verifyTopology(bs);
    const arenas = peer_root.reserveArenas(bs);
    errdefer for (arenas) |arena| {
        if (arena) |pages| bs.freePages(pages) catch {};
    };
    phase.* = .incumbent;
    const previous = try peer_root.inspectPeer(bs, &samples.initial);
    samples.initial_audit = peer_root.auditIncumbent(bs, previous, arenas);
    var after_audit: peer_root.RegisterSample = .{};
    if (!std.meta.eql(previous, try peer_root.inspectPeer(bs, &after_audit)))
        return error.ChangedPeerOwner;
    phase.* = .tables;
    const root = try peer_root.prepare(bs, before.scanout.first_pte & ~@as(u64, 4095), previous);
    errdefer bs.freePages(root.pages) catch {};
    phase.* = .recheck;
    try peer_root.verifyTopology(bs);
    const closing = peer_root.auditIncumbent(bs, previous, arenas);
    samples.closing_audit = closing;
    if (!std.meta.eql(previous, try peer_root.inspectPeer(bs, &samples.closing)))
        return error.ChangedPeerOwner;
    const initial = samples.initial_audit.?;
    var cloned: ?peer_root.Clone = null;
    if (initial.lifetime) |first| {
        if (closing.lifetime) |last| {
            if (std.meta.eql(first, last)) {
                root.recordLifetime(last);
                if (last.writable == 0 and last.arena[0] != 0 and last.arena[1] != 0 and
                    peer_root.sameDisabledGraphicsRoute(initial.routes, closing.routes))
                {
                    phase.* = .clone;
                    cloned = try peer_root.prepareClone(bs, previous, arenas, last);
                    root.recordClone(cloned.?);
                }
            }
        }
    }
    phase.* = .recheck;
    var after = std.mem.zeroes(Record);
    if (!std.meta.eql(branch, try peerCapture(bs, &after)) or !std.meta.eql(before.scanout, after.scanout) or
        !std.meta.eql(before.layout, after.layout) or !std.mem.eql(u64, &before.entries, &after.entries) or
        before.plane != after.plane or before.surface != after.surface or before.framebuffer != after.framebuffer or
        before.framebuffer_bytes != after.framebuffer_bytes)
        return error.ChangedDisplay;
    if (peer_root.sampleGraphics(bs) catch null) |sample| root.recordGraphics(sample);
    if (!std.meta.eql(previous, try peer_root.inspectPeer(bs, &samples.closing)))
        return error.ChangedPeerOwner;
    phase.* = .publish;
    try root.publish(bs);
    samples.clone = cloned;
}

pub fn runPeerPreflight() Status {
    const bs = efi.system_table.boot_services orelse return .unsupported;
    const trace = openTrace(bs) catch null;
    defer if (trace) |file| file.close() catch {};
    markPeer(trace, .entered, "ok");
    // The temporary owner supplies only an unpublished root. EFI and this
    // record cannot grant device completion or permission to change scanout.
    // Keep ESP writes outside the display and remapper sampling interval.
    var phase: PeerPhase = .display;
    var samples: PeerSamples = .{};
    const failure: ?anyerror = if (preparePeerRoot(bs, &phase, &samples)) |_| null else |err| err;
    if (samples.initial.count != 0) markPeerBlock(trace, 192, std.mem.asBytes(&samples.initial));
    if (samples.closing.count != 0) markPeerBlock(trace, 256, std.mem.asBytes(&samples.closing));
    markPeerAudit(trace, 320, 448, samples.initial_audit);
    markPeerAudit(trace, 384, 480, samples.closing_audit);
    if (samples.initial_audit != null or samples.closing_audit != null) {
        const writers = [2]peer_root.audit.Writers{
            if (samples.initial_audit) |sample| sample.result.writers else std.mem.zeroes(peer_root.audit.Writers),
            if (samples.closing_audit) |sample| sample.result.writers else std.mem.zeroes(peer_root.audit.Writers),
        };
        markPeerBlock(trace, 512, std.mem.asBytes(&writers));
        var route_blocks: [2][@sizeOf(peer_root.RouteSample)]u8 = @splat(@splat(0));
        if (samples.initial_audit) |sample| {
            if (sample.routes) |route| route_blocks[0] = std.mem.toBytes(route);
        }
        if (samples.closing_audit) |sample| {
            if (sample.routes) |route| route_blocks[1] = std.mem.toBytes(route);
        }
        if (!std.mem.allEqual(u8, std.mem.asBytes(&route_blocks), 0))
            markPeerBlock(trace, 512 + @sizeOf(@TypeOf(writers)), std.mem.asBytes(&route_blocks));
        var lifetime_blocks: [2][@sizeOf(peer_root.Lifetime)]u8 = @splat(@splat(0));
        if (samples.initial_audit) |sample| {
            if (sample.lifetime) |lifetime| lifetime_blocks[0] = std.mem.toBytes(lifetime);
        }
        if (samples.closing_audit) |sample| {
            if (sample.lifetime) |lifetime| lifetime_blocks[1] = std.mem.toBytes(lifetime);
        }
        if (!std.mem.allEqual(u8, std.mem.asBytes(&lifetime_blocks), 0))
            markPeerBlock(trace, 512 + @sizeOf(@TypeOf(writers)) + @sizeOf(@TypeOf(route_blocks)), std.mem.asBytes(&lifetime_blocks));
        if (samples.clone) |*clone|
            markPeerBlock(trace, 512 + @sizeOf(@TypeOf(writers)) + @sizeOf(@TypeOf(route_blocks)) +
                @sizeOf(@TypeOf(lifetime_blocks)), std.mem.asBytes(clone));
    }
    if (failure) |err| {
        markPeer(trace, phase, @errorName(err));
        return .unsupported;
    }
    markPeer(trace, .publish, "ok");
    return .success;
}

// The EFI application must remain loaded until the child exits boot services.
// A returned GRUB helper cannot safely own this notification.
const ExitOwner = struct {
    record: Record,
    pages: [*]align(4096) efi.Page,
    fired: bool = false,

    fn transfer(self: *ExitOwner) void {
        const marker: *volatile u64 = @ptrCast(@alignCast(&self.pages[0][8]));
        const repeated = self.fired;
        self.fired = true;
        if (repeated or marker.* != 0) {
            marker.* = 0;
            return;
        }
        const base = @intFromPtr(self.pages);
        if (self.record.ram != base) return;
        const captured = self.record.state == wire.AIR_BOOT_CAPTURED;
        if (captured and !sameBootCpu(&self.record)) return;
        // No EFI services, logging, device protocols or allocation in this path.
        for (0..wire.AIR_HANDOFF_FRAMES) |i| {
            const words: *const volatile [512]u64 = @ptrCast(&self.pages[i]);
            for (0..512) |j| {
                const expected = if (j == 0) wire.AIR_BOOT_MARKER ^ base ^ i else 0;
                if (words[j] != expected) return;
            }
        }
        self.pages[0][16..][0..@sizeOf(Record)].* = std.mem.asBytes(&self.record).*;
        if (captured and !sameBootCpu(&self.record)) return;
        @atomicStore(u64, @as(*u64, @ptrCast(@alignCast(&self.pages[0][8]))), wire.AIR_BOOT_EXIT ^ base, .release);
    }

    fn notify(_: efi.Event, ctx: ?*anyopaque) callconv(cc) void {
        const owner: *ExitOwner = @ptrCast(@alignCast(ctx.?));
        owner.transfer();
    }
};

const DevicePath = efi.protocol.DevicePath;
fn nextNode(node: *const DevicePath) *const DevicePath {
    return @ptrCast(@as([*]const u8, @ptrCast(node)) + node.length);
}
fn filePart(node: *const DevicePath, comptime len: usize) ![len]u16 {
    if (node.type != .media or node.subtype != 4 or node.length != 4 + 2 * (len + 1)) return error.ForeignPath;
    const input: *align(1) const [len + 1]u16 = @ptrCast(@as([*]const u8, @ptrCast(node)) + 4);
    if (input[len] != 0) return error.ForeignPath;
    return input[0..len].*;
}
fn isEnd(node: *const DevicePath) bool {
    return node.type == .end and node.subtype == 255 and node.length == 4;
}
const loader_prefix = std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\srvros\\");
const loader_suffix = std.unicode.utf8ToUtf16LeStringLiteral("\\loader\\AIRBOOT.EFI");
const loader_name = std.unicode.utf8ToUtf16LeStringLiteral("BOOTX64.EFI");
const path_len = loader_prefix.len + 16 + loader_suffix.len;

fn sibling(node: *const DevicePath) ![path_len]u16 {
    var path: [path_len]u16 = undefined;
    const dir = path_len - loader_name.len - 1;
    if (node.length == 4 + 2 * (dir + 1)) {
        // GRUB supplies directory and base name in separate media nodes.
        path[0..dir].* = try filePart(node, dir);
        path[dir] = '\\';
        const file = nextNode(node);
        path[dir + 1 ..].* = try filePart(file, loader_name.len);
        if (!isEnd(nextNode(file))) return error.ForeignPath;
    } else {
        path = try filePart(node, path_len);
        if (!isEnd(nextNode(node))) return error.ForeignPath;
    }
    if (!std.mem.startsWith(u16, &path, loader_prefix) or !std.mem.endsWith(u16, &path, loader_suffix)) return error.ForeignPath;
    for (path[loader_prefix.len..][0..16]) |c| {
        if (!(c >= '0' and c <= '9') and !(c >= 'a' and c <= 'f')) return error.ForeignPath;
    }
    path[path_len - loader_name.len ..].* = loader_name.*;
    return path;
}

fn childImage(bs: *Services) !Handle {
    const image = (try bs.openProtocol(efi.protocol.LoadedImage, efi.handle, .{ .get_protocol = .{} })) orelse return error.NoImage;
    const device = image.device_handle orelse return error.NoDevice;
    const dp = (try bs.openProtocol(efi.protocol.DevicePath, device, .{ .get_protocol = .{} })) orelse return error.NoDevice;
    const path = try sibling(image.file_path);
    // Copy only this volume's device prefix. Bound the walk and reject multi-instance paths.
    var storage: [4096]u8 = undefined;
    var pos: usize = 0;
    var cur: *const DevicePath = dp;
    const bytes = 4 + 2 * (path_len + 1);
    while (!isEnd(cur)) {
        if (cur.type == .end or cur.length < 4 or pos + cur.length > storage.len - bytes - 4) return error.ForeignPath;
        @memcpy(storage[pos..][0..cur.length], @as([*]const u8, @ptrCast(cur))[0..cur.length]);
        pos += cur.length;
        cur = nextNode(cur);
    }
    if (pos == 0) return error.ForeignPath;
    storage[pos..][0..4].* = .{ 4, 4, bytes, 0 };
    @memcpy(storage[pos + 4 ..][0 .. 2 * path_len], std.mem.asBytes(&path));
    storage[pos + bytes - 2 ..][0..6].* = .{ 0, 0, 0x7f, 255, 4, 0 };
    const child: *const DevicePath = @ptrCast(&storage);
    var handle: Handle = undefined;
    if (bs._loadImage(false, efi.handle, child, null, 0, &handle) != .success) return error.ChildLoad;
    return handle;
}

var exit_owner: ExitOwner = undefined;
fn launch(bs: *Services) Status {
    // Record entry even if Apple rejects the sibling loader. Revision 10
    // reserves NVS before the survey. Close the file before arming exit.
    var child: Handle = undefined;
    const status = blk: {
        const trace = openTrace(bs) catch null;
        defer if (trace) |f| f.close() catch {};
        mark(trace, .entered, 10);
        child = childImage(bs) catch return .load_error;
        break :blk publish(bs, trace, capture);
    };
    if (status != .success) {
        _ = bs._unloadImage(child);
        return status;
    }
    var event: efi.Event = undefined;
    const armed = bs._createEvent(@bitCast(efi.EventType.signal_exit_boot_services), .notify, ExitOwner.notify, &exit_owner, &event);
    if (armed != .success) {
        _ = bs._unloadImage(child);
        return armed;
    }
    const result = bs._startImage(child, null, null);
    // Never unload a live callback. A failed child cannot grant a later boot.
    if (bs._closeEvent(event) != .success) while (true) asm volatile ("pause");
    @memset(exit_owner.pages[0][8..], 0);
    return if (result == .success) .aborted else result;
}

pub fn main() Status {
    if (early) return launch(efi.system_table.boot_services orelse return .unsupported);
    return run(capture);
}

test "early seed surveys reject every failed or changed word" {
    if (!early) return error.SkipZigTest;
    const Model = struct {
        reads: usize = 0,
        fault: usize = 0,
        fn cfg(self: *@This(), offset: u32) !u32 {
            self.reads += 1;
            if (self.fault == self.reads) return error.Changed;
            return switch (offset) {
                4 => 0x900007,
                0x10 => 0xc0000004,
                0x18 => 0xb000000c,
                0x14, 0x1c => 0,
                else => unreachable,
            };
        }
        fn word(self: *@This(), offset: u64) !u32 {
            const rel = offset - (0x800000 + 12352 * 8);
            std.debug.assert(rel < 26 * 8 and rel % 4 == 0);
            self.reads += 1;
            const value: u32 = if (rel % 8 == 0) @intCast(0x8f041001 + (rel / 8) * 4096) else 0;
            return if (self.fault == self.reads) value ^ 4096 else value;
        }
    };
    var fresh = std.mem.zeroes(Record);
    fresh.mmio = 0xc0000000;
    fresh.aperture = 0xb0000000;
    var valid = fresh;
    var model = Model{};
    try seedSnapshot(&model, &valid);
    try seedSnapshot(&model, &valid);
    try std.testing.expectEqual(168, model.reads);
    try std.testing.expectEqual(2, valid.seed_passes);
    try std.testing.expectError(error.SeedDecode, seedSnapshot(&model, &valid));
    for (1..169) |i| {
        var r = fresh;
        var m = Model{ .fault = i };
        seedSnapshot(&m, &r) catch continue;
        seedSnapshot(&m, &r) catch continue;
        return error.AcceptedDrift;
    }
}

test "early seed exit transfers exactly once and rejects dirty command pages" {
    if (!early) return error.SkipZigTest;
    var pages: [wire.AIR_HANDOFF_FRAMES]efi.Page align(4096) = @splat(@splat(0));
    const base = @intFromPtr(&pages);
    for (&pages, 0..) |*page, i| std.mem.writeInt(u64, page[0..8], wire.AIR_BOOT_MARKER ^ base ^ i, .little);
    var owner = ExitOwner{ .record = std.mem.zeroes(Record), .pages = &pages };
    owner.record.ram = base;
    const marker = pages[0][8..16];
    for (&pages) |*page| {
        for ([_]usize{ 0, 8, 16, 4095 }) |offset| {
            owner.fired = false;
            page[offset] ^= 1;
            owner.transfer();
            try std.testing.expectEqual(0, std.mem.readInt(u64, marker, .little));
            if (page != &pages[0] or offset != 8) page[offset] ^= 1;
            owner.transfer();
            try std.testing.expectEqual(0, std.mem.readInt(u64, marker, .little));
        }
    }
    owner.fired = false;
    owner.record.ram ^= 4096;
    owner.transfer();
    try std.testing.expectEqual(0, std.mem.readInt(u64, marker, .little));
    owner.fired = false;
    owner.record.ram = base;
    owner.transfer();
    try std.testing.expectEqual(wire.AIR_BOOT_EXIT ^ base, std.mem.readInt(u64, marker, .little));
    try std.testing.expectEqualSlices(u8, std.mem.asBytes(&owner.record), pages[0][16..][0..@sizeOf(Record)]);
    owner.transfer();
    try std.testing.expectEqual(0, std.mem.readInt(u64, marker, .little));
}

test "early seed child is the sibling Limine on this release" {
    const full = std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\srvros\\0123456789abcdef\\loader\\AIRBOOT.EFI");
    const target = std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\srvros\\0123456789abcdef\\loader\\BOOTX64.EFI");
    const bytes = 4 + 2 * (path_len + 1);
    var data: [bytes + 4]u8 = @splat(0);
    data[0..4].* = .{ 4, 4, bytes, 0 };
    @memcpy(data[4..][0 .. 2 * path_len], std.mem.asBytes(full)[0 .. 2 * path_len]);
    data[bytes..].* = .{ 0x7f, 255, 4, 0 };
    const node: *const DevicePath = @ptrCast(&data);
    const actual = try sibling(node);
    try std.testing.expectEqualSlices(u16, target, &actual);
    for ([_]usize{ 0, 1, 2, 4, 4 + 2 * loader_prefix.len, bytes - 4, bytes - 2, bytes + 1 }) |i| {
        data[i] ^= 128;
        try std.testing.expectError(error.ForeignPath, sibling(node));
        data[i] ^= 128;
    }
}

test "early seed CPU migration and firmware entry refuse transfer" {
    if (!early) return error.SkipZigTest;
    var r = std.mem.zeroes(Record);
    r.seed_cpu = 1;
    r.seed_smi = 13;
    const sample = CpuSample{ .id = 1, .count = 13 };
    try std.testing.expect(sample.matches(&r));
    r.seed_cpu = 0;
    try std.testing.expect(!sample.matches(&r));
    r.seed_cpu = 1;
    r.seed_smi += 1;
    try std.testing.expect(!sample.matches(&r));
}

test "early seed rejects GGTT aliases across the entire EFI allocation" {
    const base = 0x300000;
    var words = [_]u32{0} ** 1024;
    for (0..wire.AIR_HANDOFF_FRAMES) |i| {
        words[1022] = base + @as(u32, @intCast(i * 4096)) + 1;
        try std.testing.expect(!disjointChunk(&words, base));
    }
    words[1022] += 4096;
    words[0] = base - 4096 + 1;
    try std.testing.expect(disjointChunk(&words, base));
    words[1] = 128;
    try std.testing.expect(!disjointChunk(&words, base));
    words[1] = 0;
    try std.testing.expect(!disjointChunk(words[0..1023], base));
    try std.testing.expect(!disjointChunk(&words, base + 1));
}

test "early seed full GGTT survey is paired with the two seed samples" {
    if (!early) return error.SkipZigTest;
    const Model = struct {
        count: usize = 0,
        drift: bool = false,
        fault: bool = false,
        alias_ram: bool = false,
        fn cfg(self: *@This(), offset: u32) !u32 {
            return switch (offset) {
                4 => 7,
                0x10 => 0xc0000004,
                0x14 => 0,
                0x50 => if (self.drift and self.count == 2048) 0x281 else 0x2c1,
                else => unreachable,
            };
        }
        fn ggttChunk(self: *@This(), offset: u64, chunk: *[1024]u32) !void {
            try std.testing.expectEqual(0x800000 + self.count * 4096, offset);
            self.count += 1;
            @memset(chunk, 0);
            if (self.fault and self.count == 1024) return error.MmioRead;
            if (self.alias_ram and self.count == 2048) chunk[1022] = 0x300001;
        }
    };
    var model = Model{};
    var r = std.mem.zeroes(Record);
    r.ram = 0x300000;
    try std.testing.expectError(error.ForeignGgtt, surveyGgtt(&model, &r));
    r.seed_passes = 1;
    model = Model{ .fault = true };
    try std.testing.expectError(error.MmioRead, surveyGgtt(&model, &r));
    model = Model{ .alias_ram = true };
    try std.testing.expectError(error.AliasedRam, surveyGgtt(&model, &r));
    model = Model{ .drift = true };
    try std.testing.expectError(error.ForeignGgtt, surveyGgtt(&model, &r));
    model = Model{};
    try surveyGgtt(&model, &r);
    model = Model{};
    try std.testing.expectError(error.ForeignGgtt, surveyGgtt(&model, &r));
    r.seed_passes = 2;
    model = Model{};
    try surveyGgtt(&model, &r);
    try std.testing.expectEqual(2, r.ggtt_surveys);
    model = Model{};
    try std.testing.expectError(error.ForeignGgtt, surveyGgtt(&model, &r));
}
