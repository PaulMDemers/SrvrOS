// Read-only EFI adapter. PCI read ABI and CPU sampling follow air-handoff.
const std = @import("std");
const efi = std.os.uefi;
const cc = efi.cc;
const Services = efi.tables.BootServices;
const Status = efi.Status;
const Handle = efi.Handle;

fn guid(a: u32, b: u16, c: u16, d: [8]u8) efi.Guid {
    return .{ .time_low = a, .time_mid = b, .time_high_and_version = c, .clock_seq_high_and_reserved = d[0], .clock_seq_low = d[1], .node = d[2..8].* };
}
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
// Equality covers this boot CPU's samples only. It never excludes SMM.
pub const CpuSample = extern struct {
    id: u32,
    count: u32,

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

const plane = [_][2]u32{
    .{ 0x6001c, 0x09ff063f }, .{ 0x70180, 0x98000400 }, .{ 0x70188, 10240 },
    .{ 0x7019c, 0 },          .{ 0x701a4, 0 },          .{ 0x701ac, 0 },
    .{ 0x71180, 0 },          .{ 0x72180, 0 },
};
const config = [_][2]u32{
    .{ 0, 0x162b8086 },    .{ 8, 0x03000009 }, .{ 0x2c, 0x013f106b },
    .{ 0x10, 0xc0000004 }, .{ 0x14, 0 },       .{ 0x18, 0xb000000c },
    .{ 0x1c, 0 },
};
pub const Snapshot = extern struct {
    device: u32,
    subsystem: u32,
    stolen: u32,
    aliases: u32,
    registers: [32]u8,
    ggtt: [32]u8,
};
const tracing = @hasDecl(@import("root"), "mapping_trace");
const Mode = extern struct { base: u64, width: u64, height: u64, pitch: u64 };
const Regions = extern struct { frame: [32]u8, ring: [32]u8 };
const Trace = extern struct {
    magic: u64,
    loaded: u64,
    prepared: u64,
    early: Snapshot,
    before: Mode,
    after: Mode,
    first: Regions,
    last: Regions,
};
fn display(bs: *Services) !Mode {
    const Gop = efi.protocol.GraphicsOutput;
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &Gop.guid })) orelse return error.NoGop;
    defer bs.freePool(@ptrCast(handles.ptr)) catch {};
    // Firmware may expose a console proxy as well as the display handle.
    var found: ?Mode = null;
    for (handles) |handle| {
        const g = (try bs.openProtocol(Gop, handle, .{ .get_protocol = .{} })) orelse return error.NoGop;
        const m = g.mode;
        if (m.mode >= m.max_mode or m.size_of_info < @sizeOf(Gop.Mode.Info)) return error.BadMode;
        const i = m.info;
        if (i.pixel_format == .blt_only) continue;
        const pitch = @as(u64, i.pixels_per_scan_line) * 4;
        if (@intFromEnum(i.pixel_format) > 1 or m.frame_buffer_base == 0 or i.horizontal_resolution == 0 or
            i.vertical_resolution == 0 or i.pixels_per_scan_line < i.horizontal_resolution or
            pitch > m.frame_buffer_size / i.vertical_resolution) return error.BadMode;
        const current = Mode{ .base = m.frame_buffer_base, .width = i.horizontal_resolution, .height = i.vertical_resolution, .pitch = pitch };
        if (found) |prior| if (!equal(prior, current)) return error.AmbiguousGop;
        found = current;
    }
    return found orelse error.NoGop;
}
const Hash = std.crypto.hash.sha2.Sha256;

fn guards(p: anytype, base: u32) ![32]u8 {
    var h = Hash.init(.{});
    for (config) |pair| {
        if (try p.cfg(pair[0]) != pair[1]) return error.ForeignDevice;
        h.update(std.mem.asBytes(&pair));
    }
    if ((try p.cfg(4)) & 0xffff != 7 or (try p.cfg(0x50)) & 0xffff != 0x2c1 or
        (try p.cfg(0x5c)) & 0xfff00000 != base) return error.Decode;
    for (plane) |pair| {
        if (try p.word(pair[0]) != pair[1]) return error.ForeignPlane;
        h.update(std.mem.asBytes(&pair));
    }
    for (0..32) |i| {
        const low = try p.word(0x100000 + 8 * i);
        const high = try p.word(0x100004 + 8 * i);
        if (if (i == 0) (low != 1 or high != 0x021ff04f) else low & 1 != 0) return error.Fence;
        h.update(std.mem.asBytes(&low));
        h.update(std.mem.asBytes(&high));
    }
    return h.finalResult();
}

// Read translation words only. Never dereference a PTE or touch a GT engine.
// Capture the entire table including the reserved ring, aliases and last slot.
pub fn survey(p: anytype, ram: u64) !Snapshot {
    return surveyRegions(p, ram, null);
}
fn surveyRegions(p: anytype, ram: u64, regions: ?*Regions) !Snapshot {
    var frame = Hash.init(.{});
    var ring = Hash.init(.{});
    const base = (try p.cfg(0x5c)) & 0xfff00000;
    if (base < 0x1000000 or base > 0xac000000 or ram < 0x100000 or ram % 4096 != 0 or
        ram >= base - 0x801000) return error.BadExtent;
    const registers = try guards(p, base);
    var h = Hash.init(.{});
    var chunk: [1024]u32 = undefined;
    var first: u64 = 0;
    var aliases: u32 = 0;
    for (0..2048) |block| {
        try p.ggttChunk(0x800000 + 4096 * block, &chunk);
        const data = std.mem.asBytes(&chunk);
        h.update(data);
        if (regions != null) {
            const start = block * 512;
            if (start < 4160) frame.update(data[0..@min(data.len, 8 * (4160 - start))]);
            if (start <= 16111 and start + 512 >= 16127) ring.update(data[8 * (16111 - start) .. 8 * (16127 - start)]);
        }
        for (0..512) |j| {
            const i = block * 512 + j;
            const low = chunk[2 * j];
            const high = chunk[2 * j + 1];
            if (low & 1 == 0) {
                if (i < 4128 or (i >= 8704 and i < 16127) or i >= 16383) return error.Missing;
                continue;
            }
            const pa = (@as(u64, high) << 32) | (low & 0xfffff000);
            if (high > 127 or pa == ram or pa == ram + 4096) return error.Alias;
            if (i == 0) first = pa;
            if (i < 4128 and (pa < base or pa >= base + 0x4000000)) return error.Original;
            if (i >= 8704 and i < 16127) {
                if (pa != base + 4096 * (i + 1)) return error.Spare;
            } else if (pa >= base + 8705 * 4096 and pa < base + 16128 * 4096) return error.Alias;
            if ((pa == first) != (i == 0 or i >= 16383)) return error.Shared;
            if (pa == first) aliases += 1;
        }
    }
    if (!std.meta.eql(registers, try guards(p, base))) return error.Drift;
    if (regions) |r| r.* = .{ .frame = frame.finalResult(), .ring = ring.finalResult() };
    return .{ .device = config[0][1], .subsystem = config[2][1], .stolen = base, .aliases = aliases, .registers = registers, .ggtt = h.finalResult() };
}

const Native = struct {
    fn nonce() u64 {
        var lo: u32 = undefined;
        var hi: u32 = undefined;
        asm volatile ("lfence; rdtsc; lfence"
            : [_] "={eax}" (lo),
              [_] "={edx}" (hi),
        );
        return (@as(u64, hi) << 32) | lo;
    }
    fn cpu() ?CpuSample {
        return CpuSample.read();
    }
    fn find(bs: *Services) !*Pci {
        const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &Pci.guid })) orelse return error.NoPci;
        defer bs.freePool(@ptrCast(handles.ptr)) catch {};
        var found: ?*Pci = null;
        for (handles) |handle| {
            const p = (try bs.openProtocol(Pci, handle, .{ .get_protocol = .{} })) orelse return error.NoPci;
            var seg: usize = 0;
            var bus: usize = 0;
            var dev: usize = 0;
            var fun: usize = 0;
            if (p.location(p, &seg, &bus, &dev, &fun) != .success) return error.NoPci;
            if (seg == 0 and bus == 0 and dev == 2 and fun == 0) {
                if (found != null or try p.cfg(0) != config[0][1] or try p.cfg(0x2c) != config[2][1]) return error.ForeignDevice;
                found = p;
            }
        }
        return found orelse error.NoPci;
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
const loader_suffix = std.unicode.utf8ToUtf16LeStringLiteral("\\loader\\PROBOOT.EFI");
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

fn childImage(bs: *Services, release: *u64) !Handle {
    const image = (try bs.openProtocol(efi.protocol.LoadedImage, efi.handle, .{ .get_protocol = .{} })) orelse return error.NoImage;
    const device = image.device_handle orelse return error.NoDevice;
    const dp = (try bs.openProtocol(efi.protocol.DevicePath, device, .{ .get_protocol = .{} })) orelse return error.NoDevice;
    const path = try sibling(image.file_path);
    release.* = 0;
    for (path[loader_prefix.len..][0..16]) |c| release.* = (release.* << 4) | (if (c <= '9') c - '0' else c - 'a' + 10);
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

pub const tag align(8) = guid(0x8f2d300c, 0xd88f, 0x4303, .{ 0xba, 0x9c, 0x7e, 0x23, 0x4f, 0x91, 0x68, 0x21 });
// Separate EFI directory entry and NVS frame. The exit callback publishes
// the correlation stamp before the observation marker. Neither grants rights.
const boot_tag align(8) = guid(0xb8fd9072, 0x07c3, 0x466f, .{ 0xab, 0x55, 0x6c, 0x15, 0x95, 0x0c, 0x4b, 0xd2 });
const Boot = extern struct {
    format: u64,
    address: u64,
    release: u64,
    start: u64,
    exited: u64,
    padding: [4096 - 40]u8,
};
const version = 0x3132314f42530001;
const Record = extern struct {
    format: u64,
    release: u64,
    nonce: u64,
    address: u64,
    synthetic: u64,
    cpu: CpuSample,
    snapshot: Snapshot,
};
pub const Page = extern struct {
    marker: u64,
    initial: Record,
    final: Record,
    padding: [4096 - 8 - 2 * @sizeOf(Record)]u8,
};
comptime {
    if (@sizeOf(Page) != 4096) @compileError("page layout");
}
fn stamp(r: Record) u64 {
    return (version ^ r.address ^ r.nonce ^ r.release) | 1;
}
fn equal(a: anytype, b: @TypeOf(a)) bool {
    return std.meta.eql(a, b);
}
fn clean(bytes: []const u8) bool {
    return std.mem.allEqual(u8, bytes, 0);
}
fn Owner(comptime Source: type) type {
    return struct {
        page: *Page,
        boot: *Boot,
        record: Record,
        fired: bool = false,
        mapping: if (tracing) Trace else void = undefined,
        fn publish(self: *@This()) void {
            const p = self.page;
            const dirty = self.fired or @atomicLoad(u64, &p.marker, .acquire) != 0;
            self.fired = true;
            @atomicStore(u64, &p.marker, 0, .release);
            if (dirty or self.record.address != @intFromPtr(p) or !equal(p.initial, self.record) or
                !clean(std.mem.asBytes(&p.final)) or !clean(&p.padding) or
                !equal(self.record.cpu, Source.cpu() orelse return)) return;
            {
                const b = self.boot;
                if (@intFromPtr(b) != self.record.address + 4096 or !clean(std.mem.asBytes(b))) return;
                const now = Native.nonce();
                if (now <= self.record.nonce) return;
                b.* = .{ .format = version, .address = self.record.address, .release = self.record.release, .start = self.record.nonce, .exited = now, .padding = @splat(0) };
                if (tracing) @memcpy(b.padding[0..@sizeOf(Trace)], std.mem.asBytes(&self.mapping));
            }
            p.final = self.record;
            if (!equal(self.record.cpu, Source.cpu() orelse return)) return;
            @atomicStore(u64, &p.marker, stamp(self.record), .release);
        }
        fn notify(_: efi.Event, ctx: ?*anyopaque) callconv(cc) void {
            const owner: *@This() = @ptrCast(@alignCast(ctx.?));
            owner.publish();
        }
    };
}

// Caller must establish the reserved mapping and successful EFI exit first.
// Return a consistency observation only. No grants, register writes or callbacks.
pub fn consistent(p: *const Page, expected_release: u64, nonce: u64, synthetic: bool, cpu: CpuSample, live: Snapshot) bool {
    const marker = @atomicLoad(u64, &p.marker, .acquire);
    const r = p.final;
    return marker == stamp(r) and r.address == @intFromPtr(p) and r.address % 4096 == 0 and
        r.format == version and r.release == expected_release and r.release != 0 and
        r.nonce == nonce and nonce != 0 and r.synthetic == @intFromBool(synthetic) and
        equal(r.cpu, cpu) and equal(r.snapshot, live) and equal(r, p.initial) and
        clean(&p.padding) and @atomicLoad(u64, &p.marker, .acquire) == marker;
}

fn prepare(comptime Source: type, p: *Page, b: *Boot, release: u64, nonce: u64, device: anytype) !Owner(Source) {
    if (nonce == 0 or release == 0) return error.BadBinding;
    const cpu = Source.cpu() orelse return error.BadCpu;
    const first = try survey(device, @intFromPtr(p));
    if (!equal(cpu, Source.cpu() orelse return error.BadCpu)) return error.Smi;
    var last: Regions = undefined;
    const second = try surveyRegions(device, @intFromPtr(p), if (tracing) &last else null);
    if (!equal(first, second) or !equal(cpu, Source.cpu() orelse return error.BadCpu)) return error.Drift;
    const r = Record{ .format = version, .release = release, .nonce = nonce, .address = @intFromPtr(p), .synthetic = @intFromBool(Source != Native), .cpu = cpu, .snapshot = first };
    @memset(std.mem.asBytes(p), 0);
    p.initial = r;
    var owner = Owner(Source){ .page = p, .record = r, .boot = b };
    if (tracing) owner.mapping.last = last;
    return owner;
}
fn stop() noreturn {
    while (true) asm volatile ("pause");
}
pub fn launch(comptime Source: type) !Status {
    const bs = efi.system_table.boot_services orelse return error.NoServices;
    const device = try Source.find(bs);
    const st = efi.system_table;
    for (st.configuration_table[0..st.number_of_table_entries]) |item|
        if (equal(item.vendor_guid, tag) or equal(item.vendor_guid, boot_tag)) return error.Duplicate;
    var release: u64 = 0;
    var image: ?Handle = null;
    if (!tracing) image = try childImage(bs, &release);
    errdefer if (image) |child| {
        _ = bs._unloadImage(child);
    };
    const base = (try device.cfg(0x5c)) & 0xfff00000;
    if (base < 0x1000000 or base > 0xac000000) return error.BadExtent;
    const pages = try bs.allocatePages(.{ .max_address = @ptrFromInt(base - 0x801000) }, .acpi_memory_nvs, 2);
    defer bs.freePages(pages) catch stop();
    const p: *Page = @ptrCast(pages.ptr);
    const b: *Boot = @ptrCast(&pages[1]);
    const start = Native.nonce();
    var mapping: Trace = undefined;
    const cpu = if (tracing) Source.cpu() orelse return error.BadCpu else undefined;
    if (tracing) {
        mapping.magic = 0x50524f4d41503031;
        mapping.before = try display(bs);
        mapping.early = try surveyRegions(device, @intFromPtr(p), &mapping.first);
        image = try childImage(bs, &release);
        mapping.loaded = Native.nonce();
        if (try Source.find(bs) != device) return error.Drift;
    }
    var owner = try prepare(Source, p, b, release, start, device);
    if (tracing) {
        if (!equal(cpu, owner.record.cpu)) return error.Smi;
        mapping.last = owner.mapping.last;
        mapping.after = try display(bs);
        mapping.prepared = Native.nonce();
        owner.mapping = mapping;
    }
    const child = image.?;
    @memset(std.mem.asBytes(b), 0);
    try bs.installConfigurationTable(&boot_tag, b);
    defer bs.uninstallConfigurationTable(&boot_tag) catch stop();
    try bs.installConfigurationTable(&tag, p);
    defer bs.uninstallConfigurationTable(&tag) catch stop();
    var event: efi.Event = undefined;
    if (bs._createEvent(@bitCast(efi.EventType.signal_exit_boot_services), .notify, Owner(Source).notify, &owner, &event) != .success) return error.NoEvent;
    _ = bs._startImage(child, null, null);
    if (bs._closeEvent(event) != .success) stop();
    @memset(std.mem.sliceAsBytes(pages), 0);
    return .aborted;
}
pub fn main() Status {
    return launch(Native) catch |err| switch (err) {
        error.ForeignDevice, error.NoPci => .unsupported,
        else => .aborted,
    };
}

// Inspect a mapped x64 EFI table and final map. No firmware calls.
pub fn transferred(st: *const efi.tables.SystemTable, map: efi.tables.MemoryMapSlice) !*const Page {
    if (st.hdr.signature != efi.tables.SystemTable.signature or st.hdr.header_size != @sizeOf(efi.tables.SystemTable) or
        st.hdr.reserved != 0 or st.boot_services != null or st.con_in != null or st.con_out != null or st.std_err != null or
        st.console_in_handle != null or st.console_out_handle != null or st.standard_error_handle != null or
        st.number_of_table_entries > 1024) return error.BadExit;
    var copy = st.*;
    copy.hdr.crc32 = 0;
    if (std.hash.Crc32.hash(std.mem.asBytes(&copy)) != st.hdr.crc32) return error.TableCrc;
    var addr: u64 = 0;
    var boot: u64 = 0;
    for (st.configuration_table[0..st.number_of_table_entries]) |item| {
        if (equal(item.vendor_guid, boot_tag)) {
            if (boot != 0) return error.Duplicate;
            boot = @intFromPtr(item.vendor_table);
        }
        if (!equal(item.vendor_guid, tag)) continue;
        if (addr != 0) return error.Duplicate;
        addr = @intFromPtr(item.vendor_table);
        if (addr < 0x100000 or addr >= 0xac000000 or addr % 4096 != 0) return error.BadExtent;
    }
    if (addr == 0 or boot != addr + 4096 or map.info.descriptor_size < @sizeOf(efi.tables.MemoryDescriptor) or
        map.info.descriptor_size % 8 != 0 or map.info.descriptor_version != 1) return error.BadMap;
    for ([_]u64{ addr, boot }) |pa| {
        var it = map.iterator();
        var reserved = false;
        while (it.next()) |d| {
            if (pa < d.physical_start or (pa - d.physical_start) / 4096 >= d.number_of_pages) continue;
            if (reserved or d.type != .acpi_memory_nvs or d.physical_start % 4096 != 0) return error.BadMap;
            reserved = true;
        }
        if (!reserved) return error.BadMap;
    }
    const b: *const Boot = @ptrFromInt(boot);
    const p: *const Page = @ptrFromInt(addr);
    if (b.format != version or b.address != addr or b.release != p.initial.release or b.start != p.initial.nonce or
        b.start >= b.exited or b.exited >= Native.nonce() or !clean(&b.padding)) return error.BadBinding;
    return p;
}

test "Pro paired full surveys include the last PTE and reject device, fence, mapping and alias drift" {
    const Model = @import("fixture.zig").Model;
    const expect = std.testing.expect;
    var m = Model{};
    const first = try survey(&m, 0x200000);
    try expect(first.aliases == 1032194 and equal(first, try survey(&m, 0x200000)));
    inline for (.{ .foreign, .plane, .fence, .missing, .ring, .alias, .ram, .guard, .read }, .{ error.ForeignDevice, error.ForeignPlane, error.Fence, error.Missing, error.Spare, error.Alias, error.Alias, error.Missing, error.Read }) |mode, err| {
        m = .{ .fail = mode };
        try std.testing.expectError(err, survey(&m, 0x200000));
    }
    m = .{ .fail = .drift };
    const a = try survey(&m, 0x200000);
    try expect(!equal(a, try survey(&m, 0x200000)));
}
test "exit copy binds address, release, boot, processor and live state without any grant" {
    const Model = @import("fixture.zig").Model;
    const expect = std.testing.expect;
    const Pair = extern struct { page: Page, boot: Boot };
    var pair: Pair align(4096) = std.mem.zeroes(Pair);
    const p = &pair.page;
    var m = Model{};
    const live = try survey(&m, 0x200000);
    const cpu = Model.cpu().?;
    const r = Record{ .format = version, .release = 1, .nonce = 2, .synthetic = 1, .address = @intFromPtr(p), .cpu = cpu, .snapshot = live };
    p.initial = r;
    var o = Owner(Model){ .page = p, .boot = &pair.boot, .record = r };
    try expect(!consistent(p, 1, 2, true, cpu, live));
    o.publish();
    try expect(consistent(p, 1, 2, true, cpu, live));
    try expect(!consistent(p, 2, 2, true, cpu, live));
    try expect(!consistent(p, 1, 3, true, cpu, live));
    try expect(!consistent(p, 1, 2, false, cpu, live));
    try expect(!consistent(p, 1, 2, true, .{ .id = 1, .count = cpu.count }, live));
    var stale = live;
    stale.ggtt[31] ^= 1;
    try expect(!consistent(p, 1, 2, true, cpu, stale));
    var moved: Page align(4096) = p.*;
    try expect(!consistent(&moved, 1, 2, true, cpu, live));
    p.final.snapshot.registers[0] ^= 1;
    try expect(!consistent(p, 1, 2, true, cpu, live));
    p.final = r;
    o.publish();
    try expect(p.marker == 0);
    for (0..6) |fault| {
        pair = std.mem.zeroes(Pair);
        p.initial = r;
        o = .{ .page = p, .boot = &pair.boot, .record = r };
        switch (fault) {
            0 => p.padding[p.padding.len - 1] = 1,
            1 => p.initial.release += 1,
            2 => p.final.nonce = 1,
            3 => p.marker = 1,
            4 => pair.boot.start = 1,
            else => Model.smi += 1,
        }
        o.publish();
        Model.smi = cpu.count;
        try expect(p.marker == 0);
    }
}
test "Pro child is the sibling loader on this release" {
    const full = std.unicode.utf8ToUtf16LeStringLiteral("\\EFI\\srvros\\0123456789abcdef\\loader\\PROBOOT.EFI");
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

test "region fingerprints include padding and both ring edges, exclude neighbors" {
    const Model = @import("fixture.zig").Model;
    var source = Model{};
    var baseline: Regions = undefined;
    const full = try surveyRegions(&source, 0x200000, &baseline);
    for ([_]usize{ 0, 4159, 4160, 16110, 16111, 16126, 16127 }) |page| {
        source.flag_page = page;
        var changed: Regions = undefined;
        const other = try surveyRegions(&source, 0x200000, &changed);
        try std.testing.expect(!equal(full.ggtt, other.ggtt));
        try std.testing.expect(equal(baseline.frame, changed.frame) == (page >= 4160));
        try std.testing.expect(equal(baseline.ring, changed.ring) == (page < 16111 or page >= 16127));
    }
}

test "pre-GOP candidate compares the ring translation slice without inspecting the queue" {
    // Host model only. No native call site or new EFI register access.
    const Model = @import("fixture.zig").Model;
    const Probe = struct {
        const first = 16111;
        const block = first / 512;
        const offset = 8 * (first % 512);
        const bytes = 16 * 8;
        comptime {
            if (offset + bytes > 4096) @compileError("split ring");
        }

        fn capture(m: *Model) ![32]u8 {
            const base = (try m.cfg(0x5c)) & 0xfff00000;
            if (base < 0x1000000 or base > 0xac000000) return error.BadExtent;
            const before = try guards(m, base);
            var chunk: [1024]u32 = undefined;
            try m.ggttChunk(0x800000 + block * 4096, &chunk);
            if (!equal(before, try guards(m, base))) return error.Drift;
            for (0..16) |i| {
                const j = offset / 4 + 2 * i;
                const pa = base + @as(u32, @intCast(4096 * (first + i + 1)));
                if (chunk[j] != (pa | 1) or chunk[j + 1] != 0) return error.Ring;
            }
            var digest: [32]u8 = undefined;
            Hash.hash(std.mem.asBytes(&chunk)[offset..][0..bytes], &digest, .{});
            return digest;
        }
    };
    var m = Model{};
    const early = try Probe.capture(&m);
    var regions: Regions = undefined;
    const full = try surveyRegions(&m, 0x200000, &regions);
    try std.testing.expect(equal(early, regions.ring));
    for (16111..16127) |page| {
        m = .{ .flag_page = page };
        try std.testing.expectError(error.Ring, Probe.capture(&m));
    }
    for ([_]usize{ 16110, 16127 }) |page| {
        m = .{ .flag_page = page };
        try std.testing.expect(equal(early, try Probe.capture(&m)));
        try std.testing.expect(!equal(full.ggtt, (try survey(&m, 0x200000)).ggtt));
    }
    // A matching local digest can coexist with an alias elsewhere.
    m = .{ .fail = .alias };
    try std.testing.expect(equal(early, try Probe.capture(&m)));
    try std.testing.expectError(error.Alias, survey(&m, 0x200000));
    // The framebuffer tail at page 4127 is outside the early slice too.
    m = .{ .fail = .missing };
    try std.testing.expect(equal(early, try Probe.capture(&m)));
    try std.testing.expectError(error.Missing, survey(&m, 0x200000));
    inline for (.{ .foreign, .plane, .fence, .ring, .read }, .{ error.ForeignDevice, error.ForeignPlane, error.Fence, error.Ring, error.Read }) |mode, err| {
        m = .{ .fail = mode };
        try std.testing.expectError(err, Probe.capture(&m));
    }
}
