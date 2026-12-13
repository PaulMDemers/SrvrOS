const std = @import("std");
const efi = std.os.uefi;
pub const audit = @import("peer_audit.zig");
const c = @cImport({
    @cInclude("srvros/air_efi_peer.h");
    @cInclude("srvros/air_gpu_boot.h");
    @cInclude("srvros/intel_dma_observe.h");
    @cInclude("srvros/intel_gt_access.h");
    @cInclude("srvros/intel_peer_dma_tables.h");
});

pub const arena_pages = c.AIR_EFI_PEER_TABLE_PAGES;
const page_bytes = 4096;
pub const scratch_offset = 128;
const Services = efi.tables.BootServices;
const Descriptor = efi.tables.MemoryDescriptor;
const air_peer_cap = 0x00d2008c20660462;
const config_guid: efi.Guid align(8) = .{
    .time_low = @truncate(c.AIR_EFI_PEER_GUID_LOW),
    .time_mid = @truncate(c.AIR_EFI_PEER_GUID_LOW >> 32),
    .time_high_and_version = @truncate(c.AIR_EFI_PEER_GUID_LOW >> 48),
    .clock_seq_high_and_reserved = @truncate(c.AIR_EFI_PEER_GUID_HIGH),
    .clock_seq_low = @truncate(c.AIR_EFI_PEER_GUID_HIGH >> 8),
    .node = std.mem.toBytes(c.AIR_EFI_PEER_GUID_HIGH)[2..8].*,
};
const Receipt = c.struct_air_efi_peer_prepared;
pub const GraphicsSample = c.struct_air_efi_peer_graphics;
pub const Lifetime = c.struct_air_efi_peer_lifetime;
pub const Clone = c.struct_air_efi_peer_clone;
pub const Arenas = [2]?[]align(page_bytes) efi.Page;
const PeerState = c.struct_air_efi_peer_incumbent;
const BridgeRead = *const fn (*RootBridge, u32, u64, usize, *u32) callconv(efi.cc) efi.Status;
const RootBridge = extern struct {
    parent: efi.Handle,
    poll: [2]usize,
    mem_read: BridgeRead,
    mem_write: usize,
    io: [2]usize,
    pci_read: BridgeRead,
    pci_write: usize,
    copy_mem: usize,
    dma: [5]usize,
    attributes_and_configuration: [3]usize,
    segment: u32,

    pub const guid: efi.Guid align(8) = .{
        .time_low = 0x2f707ebb,
        .time_mid = 0x4a1a,
        .time_high_and_version = 0x11d4,
        .clock_seq_high_and_reserved = 0x9a,
        .clock_seq_low = 0x38,
        .node = .{ 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d },
    };

    fn word(self: *RootBridge, offset: u64) !u32 {
        return self.memWord(c.INTEL_DMA_AIR_PEER_UNIT + offset);
    }

    fn memWord(self: *RootBridge, address: u64) !u32 {
        var value: u32 = undefined;
        if (self.mem_read(self, 2, address, 1, &value) != .success or value == 0xffffffff)
            return error.PeerMmioRead;
        return value;
    }

    fn pciWord(self: *RootBridge, address: u64) !u32 {
        const value = try self.pciWordRaw(address);
        if (value == 0xffffffff) return error.PeerPciRead;
        return value;
    }

    fn pciWordRaw(self: *RootBridge, address: u64) !u32 {
        var value: u32 = undefined;
        if (self.pci_read(self, 2, address, 1, &value) != .success) return error.PeerPciRead;
        return value;
    }

    fn pair(self: *RootBridge, offset: u64) !u64 {
        return self.memPair(c.INTEL_DMA_AIR_PEER_UNIT + offset);
    }

    fn memPair(self: *RootBridge, address: u64) !u64 {
        const high = try self.memWord(address + 4);
        const low = try self.memWord(address);
        if (high != try self.memWord(address + 4)) return error.PeerMmioChanged;
        return (@as(u64, high) << 32) | low;
    }
};

comptime {
    if (@offsetOf(RootBridge, "segment") != 0x90) @compileError("Unexpected x64 EFI PCI Root Bridge I/O layout");
}
pub const Prepared = struct {
    pages: []align(page_bytes) efi.Page,

    pub fn recordGraphics(self: Prepared, sample: GraphicsSample) void {
        const target: *GraphicsSample = @ptrCast(@alignCast(&self.pages[arena_pages][@sizeOf(Receipt)]));
        target.* = sample;
        target.tag = c.AIR_EFI_PEER_GRAPHICS_TAG[0..8].*;
    }

    pub fn recordLifetime(self: Prepared, sample: Lifetime) void {
        const target: *Lifetime = @ptrCast(@alignCast(&self.pages[arena_pages][c.AIR_EFI_PEER_LIFETIME_OFFSET]));
        target.* = sample;
        target.tag = c.AIR_EFI_PEER_LIFETIME_TAG[0..8].*;
    }

    pub fn recordClone(self: Prepared, sample: Clone) void {
        const target: *Clone = @ptrCast(@alignCast(&self.pages[arena_pages][c.AIR_EFI_PEER_CLONE_OFFSET]));
        target.* = sample;
    }

    pub fn publish(self: Prepared, bs: *Services) !void {
        const st = efi.system_table;
        if (st.number_of_table_entries > 1024) return error.BadConfigDirectory;
        for (st.configuration_table[0..st.number_of_table_entries]) |entry|
            if (config_guid.eql(entry.vendor_guid)) return error.DuplicatePeerRoot;
        try bs.installConfigurationTable(&config_guid, &self.pages[arena_pages]);
    }
};

fn checksum(bytes: []const u8) bool {
    var sum: u8 = 0;
    for (bytes) |byte| sum +%= byte;
    return sum == 0;
}

fn acpiSpan(map: efi.tables.MemoryMapSlice, address: u64, bytes: usize) ![]const u8 {
    if (address < page_bytes or address >= 1 << 32 or bytes > (1 << 32) - address) return error.BadAcpiAddress;
    var found = false;
    var regions = map.iterator();
    while (regions.next()) |region| {
        const start = region.physical_start;
        if (region.number_of_pages > (std.math.maxInt(u64) - start) / page_bytes) return error.BadMemoryMap;
        const end = start + region.number_of_pages * page_bytes;
        if (address >= end or address + bytes <= start) continue;
        if (found or address < start or address + bytes > end or
            (region.type != .acpi_reclaim_memory and region.type != .acpi_memory_nvs)) return error.BadAcpiAddress;
        found = true;
    }
    if (!found) return error.BadAcpiAddress;
    const pointer: [*]const u8 = @ptrFromInt(address);
    return pointer[0..bytes];
}

pub fn verifyTopology(bs: *Services) !void {
    const st = efi.system_table;
    if (st.number_of_table_entries > 1024) return error.BadConfigDirectory;
    var rsdp_address: u64 = 0;
    for (st.configuration_table[0..st.number_of_table_entries]) |entry| {
        if (!efi.tables.ConfigurationTable.acpi_20_table_guid.eql(entry.vendor_guid)) continue;
        if (rsdp_address != 0) return error.DuplicateAcpi;
        rsdp_address = @intFromPtr(entry.vendor_table);
    }
    const info = try bs.getMemoryMapInfo();
    if (info.len > 4096 or info.descriptor_size < @sizeOf(Descriptor) or info.descriptor_size > 256 or
        info.descriptor_size % @alignOf(Descriptor) != 0) return error.BadMemoryMap;
    const scratch = try bs.allocatePool(.loader_data, (info.len + 8) * info.descriptor_size);
    defer bs.freePool(scratch.ptr) catch {};
    const map = try bs.getMemoryMap(scratch);
    if (map.info.descriptor_size != info.descriptor_size) return error.BadMemoryMap;
    const rsdp = try acpiSpan(map, rsdp_address, 36);
    if (!std.mem.eql(u8, rsdp[0..8], "RSD PTR ") or rsdp[15] < 2 or
        std.mem.readInt(u32, rsdp[20..24], .little) != 36 or !checksum(rsdp[0..20]) or !checksum(rsdp))
        return error.BadRsdp;
    const xsdt_address = std.mem.readInt(u64, rsdp[24..32], .little);
    const header = try acpiSpan(map, xsdt_address, 36);
    const length = std.mem.readInt(u32, header[4..8], .little);
    if (!std.mem.eql(u8, header[0..4], "XSDT") or length < 36 or length > 4096 or (length - 36) % 8 != 0)
        return error.BadXsdt;
    const xsdt = try acpiSpan(map, xsdt_address, length);
    if (!checksum(xsdt)) return error.BadXsdt;
    var matched = false;
    var offset: usize = 36;
    while (offset < xsdt.len) : (offset += 8) {
        const address = std.mem.readInt(u64, xsdt[offset..][0..8], .little);
        const name = try acpiSpan(map, address, 8);
        if (!std.mem.eql(u8, name[0..4], "DMAR")) continue;
        if (matched or std.mem.readInt(u32, name[4..8], .little) != c.INTEL_DMA_TABLE_BYTES) return error.ForeignDmar;
        const dmar = try acpiSpan(map, address, c.INTEL_DMA_TABLE_BYTES);
        var hash: u64 = 14695981039346656037;
        for (dmar) |byte| hash = (hash ^ byte) *% 1099511628211;
        if (hash != c.INTEL_DMA_DMAR_HASH or !checksum(dmar)) return error.ForeignDmar;
        matched = true;
    }
    if (!matched) return error.MissingDmar;
}

fn rootBridge(bs: *Services) !*RootBridge {
    const handles = (try bs.locateHandleBuffer(.{ .by_protocol = &RootBridge.guid })) orelse return error.NoRootBridge;
    defer bs.freePool(@ptrCast(handles.ptr)) catch {};
    var bridge: ?*RootBridge = null;
    for (handles) |handle| {
        const candidate = (try bs.openProtocol(RootBridge, handle, .{ .get_protocol = .{} })) orelse continue;
        if (candidate.segment != 0) continue;
        if (bridge != null) return error.DuplicateRootBridge;
        bridge = candidate;
    }
    return bridge orelse error.NoRootBridge;
}

pub fn hostBridgeId(bs: *Services) !u32 {
    const bridge = try rootBridge(bs);
    return bridge.pciWord(0);
}

fn graphicsCommand(bridge: *RootBridge) !u32 {
    const igd = 0x20000; // EFI PCI address encoding for 00:02.0.
    if (try bridge.pciWord(igd) != 0x16268086 or try bridge.pciWord(igd + 0x2c) != 0x011b106b or
        try bridge.pciWord(igd + 0x10) != 0xc0000004 or try bridge.pciWord(igd + 0x14) != 0)
        return error.ForeignGraphicsDevice;
    const command = (try bridge.pciWord(igd + 4)) & 0xffff;
    if (command == 0xffff) return error.PeerPciRead;
    return command;
}

pub fn sampleGraphics(bs: *Services) !GraphicsSample {
    const bridge = try rootBridge(bs);
    const command = try graphicsCommand(bridge);
    var sample = std.mem.zeroes(GraphicsSample);
    sample.command = command;
    if (command & 2 != 0) {
        const request = bridge.memWord(0xc0000000 + c.INTEL_GT_REQUEST) catch null;
        const ack = bridge.memWord(0xc0000000 + c.INTEL_GT_ACK) catch null;
        if (request != null and ack != null and
            request == (bridge.memWord(0xc0000000 + c.INTEL_GT_REQUEST) catch null) and
            ack == (bridge.memWord(0xc0000000 + c.INTEL_GT_ACK) catch null))
        {
            sample.request = request.?;
            sample.ack = ack.?;
            sample.mmio = 1;
        }
    }
    if (command != try graphicsCommand(bridge)) return error.ChangedGraphicsCommand;
    return sample;
}

// Fixed little-endian ESP record. The count distinguishes unread registers from zero.
pub const RegisterSample = extern struct {
    magic: [4]u8 = "PVT1".*,
    count: u32 = 0,
    status: u32 = 0,
    version: u32 = 0,
    cap: u64 = 0,
    ecap: u64 = 0,
    faults: u32 = 0,
    pmen: u32 = 0,
    root: u64 = 0,
    irta: u64 = 0,
    closing_status: u32 = 0,
    reserved: u32 = 0,
};

comptime {
    if (@sizeOf(RegisterSample) != 64) @compileError("Unexpected EFI peer register record layout");
}

pub fn inspectPeer(bs: *Services, sample: *RegisterSample) !PeerState {
    sample.* = .{};
    const pci = try rootBridge(bs);
    inline for (.{
        .{ "status", 0x1c }, .{ "version", 0 }, .{ "cap", 8 },
        .{ "ecap", 16 }, .{ "faults", 0x34 }, .{ "pmen", 0x64 },
        .{ "root", 0x20 }, .{ "irta", 0xb8 }, .{ "closing_status", 0x1c },
    }) |reg| {
        const field = &@field(sample, reg[0]);
        field.* = if (@TypeOf(field.*) == u32) try pci.word(reg[1]) else try pci.pair(reg[1]);
        sample.count += 1;
    }
    // Accept the observed firmware state for table construction only.
    // Limine and the kernel's independent disabled-state check are unchanged.
    const previous: PeerState = .{ .unit = c.INTEL_DMA_AIR_PEER_UNIT, .status = sample.status,
        .root = sample.root, .irta = sample.irta };
    if (!c.air_efi_peer_incumbent_valid(&previous) or sample.version != 0x10 or
        sample.cap != air_peer_cap or sample.ecap != 0x00f010da or
        sample.faults != 0 or sample.pmen != 0 or sample.closing_status != previous.status)
        return error.ForeignPeerState;
    return previous;
}

const descriptor_missing = std.math.maxInt(u32);
const descriptor_ambiguous = descriptor_missing - 1;
const DescriptorReceipt = extern struct {
    magic: [4]u8 = "PVD1".*,
    kind: u32,
    begin: u64 = 0,
    end: u64 = 0,
    attributes: u64 = 0,
};

comptime {
    if (@sizeOf(DescriptorReceipt) != 32) @compileError("Unexpected EFI descriptor receipt layout");
}

pub const AuditSample = struct {
    result: audit.Result,
    descriptor: ?DescriptorReceipt = null,
    routes: ?RouteSample = null,
    lifetime: ?Lifetime = null,
};

const graphics_unit = 0xfed90000;
const RouteState = enum(u32) {
    unavailable = 1, disabled, format, root_refused, absent_bus, context_refused, observed, changed, budget,
};

pub const RouteSample = extern struct {
    magic: [4]u8 = "PVR1".*,
    state: RouteState = .unavailable,
    pci_ok: u32 = 0,
    table_pages: u32 = 0,
    dmar_hash: u64 = c.INTEL_DMA_DMAR_HASH,
    audit_digest: u64,
    graphics_version: u32 = 0,
    graphics_before: u32 = 0,
    graphics_after: u32 = 0,
    peer_context_valid: u32 = 0,
    graphics_root: u64 = 0,
    graphics_context: u64 = 0,
    pci_ids: [8]u32 = @splat(0),
    peer_context: audit.SlotContext = @splat(@splat(0)),
    graphics_slot: audit.SlotContext = @splat(@splat(0)),
};

pub fn sameDisabledGraphicsRoute(before: ?RouteSample, after: ?RouteSample) bool {
    const first = before orelse return false;
    const last = after orelse return false;
    return first.state == .disabled and first.graphics_root == 0 and
        first.pci_ok == 0xff and first.peer_context_valid == 1 and std.meta.eql(first, last);
}

comptime {
    if (@sizeOf(RouteSample) != 352) @compileError("Unexpected EFI peer routing layout");
}

fn readGraphicsContext(sample: *RouteSample, pages: anytype, used_pages: u32) RouteState {
    if (sample.graphics_version != 0x10) return .format;
    if (sample.graphics_before & (1 << 31) == 0) return .disabled;
    const root = sample.graphics_root;
    if (sample.graphics_before & (1 << 30) == 0 or root == 0 or root & 4095 != 0 or root >= 1 << 39)
        return .format;
    if (used_pages >= audit.max_pages) return .budget;
    const table = pages.page(root) orelse return .root_refused;
    sample.table_pages += 1;
    const bus_zero = table[0];
    const high = table[1];
    if (high != 0 or bus_zero & ~@as(u64, 0x000ffffffffff001) != 0) return .format;
    if (bus_zero & 1 == 0)
        return if (bus_zero == table[0] and high == table[1]) .absent_bus else .changed;
    const context = bus_zero & 0x000ffffffffff000;
    sample.graphics_context = context;
    if (context == 0 or context == root or context >= 1 << 39) return .format;
    if (used_pages + sample.table_pages >= audit.max_pages) return .budget;
    const entries = pages.page(context) orelse return .context_refused;
    sample.table_pages += 1;
    for (&sample.graphics_slot, 0..) |*entry, function| {
        const offset = 0x20 + function * 2;
        entry.* = .{ entries[offset], entries[offset + 1] };
    }
    for (sample.graphics_slot, 0..) |entry, function| {
        const offset = 0x20 + function * 2;
        if (entry[0] != entries[offset] or entry[1] != entries[offset + 1]) return .changed;
    }
    return if (bus_zero == table[0] and high == table[1]) .observed else .changed;
}

fn readRoutes(bs: *Services, pages: FirmwarePages, result: *const audit.Result) RouteSample {
    var sample: RouteSample = .{ .audit_digest = result.summary.digest };
    if (result.slot_context) |context| {
        sample.peer_context_valid = 1;
        sample.peer_context = context;
    }
    const bridge = rootBridge(bs) catch return sample;
    for (&sample.pci_ids, 0..) |*id, function| {
        id.* = bridge.pciWordRaw(0x20000 | (@as(u64, function) << 8)) catch continue;
        sample.pci_ok |= @as(u32, 1) << @intCast(function);
    }
    sample.graphics_before = bridge.memWord(graphics_unit + 0x1c) catch return sample;
    sample.graphics_version = bridge.memWord(graphics_unit) catch return sample;
    sample.graphics_root = bridge.memPair(graphics_unit + 0x20) catch return sample;
    sample.state = readGraphicsContext(&sample, pages, result.summary.pages);
    const end_root = bridge.memPair(graphics_unit + 0x20) catch {
        sample.state = .changed;
        return sample;
    };
    sample.graphics_after = bridge.memWord(graphics_unit + 0x1c) catch {
        sample.state = .changed;
        return sample;
    };
    if (sample.graphics_before != sample.graphics_after or sample.graphics_root != end_root)
        sample.state = .changed;
    return sample;
}

test "graphics context stays in the admitted table pages and budget" {
    const root: u64 = 0x8afa8000;
    const context: u64 = 0x7877f000;
    const Fixture = struct {
        root_page: audit.Page = @splat(0),
        context_page: audit.Page = @splat(0),
        reads: usize = 0,

        fn page(self: *@This(), address: u64) ?*const volatile audit.Page {
            self.reads += 1;
            return switch (address) {
                root => &self.root_page,
                context => &self.context_page,
                else => null,
            };
        }
    };
    var fixture: Fixture = .{};
    fixture.root_page[0] = context | 1;
    fixture.context_page[0x20] = 0x773a6001;
    fixture.context_page[0x21] = 1;
    const sample: RouteSample = .{ .audit_digest = 1, .graphics_version = 0x10, .graphics_root = root };
    var route = sample;
    try std.testing.expectEqual(RouteState.disabled, readGraphicsContext(&route, &fixture, 127));
    try std.testing.expectEqual(@as(usize, 0), fixture.reads);
    route.graphics_before = 0xc0000000;
    try std.testing.expectEqual(RouteState.budget, readGraphicsContext(&route, &fixture, 127));
    try std.testing.expectEqual(@as(usize, 1), fixture.reads);
    try std.testing.expectEqual(@as(u32, 1), route.table_pages);
    route.table_pages = 0;
    try std.testing.expectEqual(RouteState.observed, readGraphicsContext(&route, &fixture, 126));
    try std.testing.expectEqual(@as(u32, 2), route.table_pages);
    try std.testing.expectEqual(@as(u64, context), route.graphics_context);
    try std.testing.expectEqual([2]u64{ 0x773a6001, 1 }, route.graphics_slot[0]);
    route = sample;
    route.graphics_before = 0xc0000000;
    fixture.root_page[0] = 0x12345001;
    try std.testing.expectEqual(RouteState.context_refused, readGraphicsContext(&route, &fixture, 126));
    try std.testing.expectEqual(@as(u64, 0x12345000), route.graphics_context);
}

const boot_table_regions = [_]struct { begin: u64, end: u64 }{
    .{ .begin = 0x78704000, .end = 0x78883000 },
    .{ .begin = 0x763ef000, .end = 0x78559000 },
    .{ .begin = 0x763c3000, .end = 0x763d9000 },
};

const FirmwarePages = struct {
    map: efi.tables.MemoryMapSlice,
    incumbent: PeerState,

    fn descriptor(self: FirmwarePages, address: u64) DescriptorReceipt {
        return self.descriptorSpan(address, page_bytes);
    }

    fn descriptorSpan(self: FirmwarePages, address: u64, bytes: usize) DescriptorReceipt {
        const ambiguous: DescriptorReceipt = .{ .kind = descriptor_ambiguous };
        var found: DescriptorReceipt = .{ .kind = descriptor_missing };
        if (address % page_bytes != 0 or address > std.math.maxInt(u64) - bytes) return ambiguous;
        const page_end = address + bytes;
        var regions = self.map.iterator();
        while (regions.next()) |region| {
            const start = region.physical_start;
            if (region.number_of_pages > (std.math.maxInt(u64) - start) / page_bytes) return ambiguous;
            const end = start + region.number_of_pages * page_bytes;
            if (address >= end or page_end <= start) continue;
            const kind = @intFromEnum(region.type);
            if (found.kind != descriptor_missing or address < start or page_end > end or
                start % page_bytes != 0 or kind >= descriptor_ambiguous) return ambiguous;
            found = .{ .kind = kind, .begin = start, .end = end, .attributes = @bitCast(region.attribute) };
        }
        return found;
    }

    pub fn page(self: FirmwarePages, address: u64) ?*const volatile audit.Page {
        if (address == self.incumbent.irta & ~@as(u64, page_bytes - 1)) return null;
        const region = self.descriptor(address);
        if (region.kind == @intFromEnum(efi.tables.MemoryType.boot_services_data)) {
            // The current descriptor must cover the page, and the fixed
            // window limits what can be read when EFI moves its boundaries.
            if (self.incumbent.root != 0x8afa8000 or self.incumbent.irta != 0x8afa7007 or
                region.attributes != 0xf) return null;
            // Both Air samples found a table below the third window.
            // Require the exact observed descriptor for the extra pages.
            // descriptorSpan already checked unique full-page containment.
            if (region.begin == 0x763a9000 and region.end == 0x763ce000)
                return @ptrFromInt(address);
            for (boot_table_regions) |window|
                if (address >= window.begin and address <= window.end - page_bytes) return @ptrFromInt(address);
            return null;
        }
        if (address < audit.region_begin or address >= audit.region_end) return null;
        const attributes: efi.tables.MemoryDescriptorAttribute = @bitCast(region.attributes);
        if (attributes.rp or (region.kind != @intFromEnum(efi.tables.MemoryType.reserved_memory_type) and
            region.kind != @intFromEnum(efi.tables.MemoryType.runtime_services_data) and
            region.kind != @intFromEnum(efi.tables.MemoryType.acpi_memory_nvs))) return null;
        return @ptrFromInt(address);
    }
};

pub fn reserveArenas(bs: *Services) Arenas {
    var result: Arenas = @splat(null);
    const ceilings = [_]usize{ 0x40000000, 0x80000000 };
    for (&result, ceilings) |*arena, ceiling| {
        const max: [*]align(page_bytes) efi.Page = @ptrFromInt(ceiling - page_bytes);
        arena.* = bs.allocatePages(.{ .max_address = max }, .acpi_memory_nvs, c.AIR_EFI_PEER_CLONE_PAGES) catch null;
    }
    return result;
}

pub fn auditIncumbent(bs: *Services, previous: PeerState, arenas: Arenas) AuditSample {
    const unavailable: AuditSample = .{ .result = .{ .summary = .{ .root = previous.root } } };
    if (previous.status != c.AIR_EFI_PEER_FIRMWARE_GSTS) return unavailable;
    const copies = bs.allocatePages(.any, .loader_data, audit.max_pages) catch return unavailable;
    defer bs.freePages(copies) catch {};
    const info = bs.getMemoryMapInfo() catch return unavailable;
    if (info.len > 4096 or info.descriptor_size < @sizeOf(Descriptor) or info.descriptor_size > 256 or
        info.descriptor_size % @alignOf(Descriptor) != 0) return unavailable;
    const scratch = bs.allocatePool(.loader_data, (info.len + 8) * info.descriptor_size) catch return unavailable;
    defer bs.freePool(scratch.ptr) catch {};
    const map = bs.getMemoryMap(scratch) catch return unavailable;
    if (map.info.descriptor_size != info.descriptor_size) return unavailable;
    const agaw: u5 = @truncate(@as(u64, air_peer_cap) >> 8);
    const pages: FirmwarePages = .{ .map = map, .incumbent = previous };
    var lifetime = std.mem.zeroes(Lifetime);
    lifetime.tag = c.AIR_EFI_PEER_LIFETIME_TAG[0..8].*;
    var regions: [3]?audit.Region = @splat(null);
    for (arenas, 0..) |optional, index| {
        const arena = optional orelse continue;
        const base = @intFromPtr(arena.ptr);
        regions[index] = .{ .begin = base, .end = base + arena.len * page_bytes };
        lifetime.arena[index] = base;
    }
    const irta_page = previous.irta & ~@as(u64, page_bytes - 1);
    const irta = pages.descriptor(irta_page);
    regions[2] = .{ .begin = irta_page, .end = irta_page + page_bytes };
    lifetime.irta_type = irta.kind;
    lifetime.irta_begin = irta.begin;
    lifetime.irta_end = irta.end;
    lifetime.irta_attributes = irta.attributes;
    const observation = audit.scanRanges(pages, previous.root, agaw, @ptrCast(copies.ptr), regions);
    const result = observation.audit;
    const summary = result.summary;
    lifetime.audit_digest = summary.digest;
    lifetime.audit_pages = summary.pages;
    lifetime.writable = observation.writable;
    return .{
        .result = result,
        .descriptor = if (summary.state == .outside) pages.descriptor(summary.stopped_page) else null,
        .routes = readRoutes(bs, pages, &result),
        .lifetime = if (summary.state == .complete and summary.passthrough == 0 and summary.device_tlb == 0) lifetime else null,
    };
}

test "admit only the observed Air table descriptors and exclude the interrupt table" {
    const context = boot_table_regions[0];
    const translation = boot_table_regions[1];
    const additional = boot_table_regions[2];
    var descriptors: [boot_table_regions.len + 1]Descriptor = undefined;
    for (boot_table_regions, descriptors[0..boot_table_regions.len]) |window, *descriptor| {
        descriptor.* = .{
            .type = .boot_services_data,
            .physical_start = window.begin,
            .virtual_start = 0,
            .number_of_pages = (window.end - window.begin) / page_bytes,
            .attribute = @bitCast(@as(u64, 0xf)),
        };
    }
    const interrupt = &descriptors[boot_table_regions.len];
    interrupt.* = .{
        .type = .reserved_memory_type,
        .physical_start = audit.region_begin,
        .virtual_start = 0,
        .number_of_pages = 1,
        .attribute = @bitCast(@as(u64, 1 << 13)),
    };
    var pages: FirmwarePages = .{ .map = .{
        .info = .{ .key = @enumFromInt(0), .descriptor_size = @sizeOf(Descriptor), .descriptor_version = 1, .len = descriptors.len },
        .ptr = @ptrCast(&descriptors),
    }, .incumbent = .{ .unit = c.INTEL_DMA_AIR_PEER_UNIT, .status = c.AIR_EFI_PEER_FIRMWARE_GSTS,
        .root = 0x8afa8000, .irta = 0x8afa7007 } };
    const ram = pages.descriptor(0x7877f000);
    try std.testing.expectEqual(@intFromEnum(efi.tables.MemoryType.boot_services_data), ram.kind);
    try std.testing.expectEqual(context.begin, ram.begin);
    try std.testing.expectEqual(context.end, ram.end);
    try std.testing.expectEqual(@as(u64, 0xf), ram.attributes);
    try std.testing.expect(pages.page(0x7877f000) != null);
    try std.testing.expect(pages.page(0x773a6000) != null);
    try std.testing.expect(pages.page(0x763d1000) != null);
    try std.testing.expect(pages.page(additional.begin - page_bytes) == null);
    try std.testing.expect(pages.page(additional.end) == null);
    // Replay both EFI samples from release cb7dc61be4b41557.
    descriptors[2].physical_start = 0x763a9000;
    descriptors[2].number_of_pages = 37;
    try std.testing.expect(pages.page(0x763b8000) != null);
    try std.testing.expect(pages.page(0x763a9000) != null);
    try std.testing.expect(pages.page(0x763a8000) == null);
    try std.testing.expect(pages.page(0x763cd000) != null);
    try std.testing.expect(pages.page(0x763ce000) == null);
    try std.testing.expect(pages.page(0x763b8001) == null);
    descriptors[2].number_of_pages += 1;
    try std.testing.expect(pages.page(0x763b8000) == null);
    descriptors[2].number_of_pages -= 1;
    descriptors[2].physical_start += page_bytes;
    try std.testing.expect(pages.page(0x763b8000) == null);
    descriptors[2].physical_start -= page_bytes;
    pages.incumbent.irta += page_bytes;
    try std.testing.expect(pages.page(0x763b8000) == null);
    pages.incumbent.irta -= page_bytes;
    pages.incumbent.root += page_bytes;
    try std.testing.expect(pages.page(0x763b8000) == null);
    pages.incumbent.root -= page_bytes;
    descriptors[2].attribute = @bitCast(@as(u64, 8));
    try std.testing.expect(pages.page(0x763b8000) == null);
    descriptors[2].attribute = @bitCast(@as(u64, 0xf));
    descriptors[2].type = .conventional_memory;
    try std.testing.expect(pages.page(0x763b8000) == null);
    descriptors[2].type = .boot_services_data;
    descriptors[2].physical_start = 0x763c2000;
    descriptors[2].number_of_pages = (0x763e8000 - 0x763c2000) / page_bytes;
    try std.testing.expect(pages.page(0x763d1000) != null);
    try std.testing.expect(pages.page(additional.begin - page_bytes) == null);
    try std.testing.expect(pages.page(additional.end) == null);
    descriptors[2].type = .conventional_memory;
    try std.testing.expect(pages.page(0x763d1000) == null);
    descriptors[2].type = .boot_services_data;
    descriptors[2].attribute = @bitCast(@as(u64, 0xf | (1 << 13)));
    try std.testing.expect(pages.page(0x763d1000) == null);
    descriptors[2].attribute = @bitCast(@as(u64, 0xf));
    descriptors[1].number_of_pages -= 1;
    try std.testing.expect(pages.page(0x773a6000) != null);
    try std.testing.expect(pages.page(translation.end - page_bytes) == null);
    descriptors[1].number_of_pages += 1;
    try std.testing.expect(pages.page(translation.end) == null);
    pages.incumbent.root += page_bytes;
    try std.testing.expect(pages.page(0x7877f000) == null);
    try std.testing.expect(pages.page(0x773a6000) == null);
    pages.incumbent.root -= page_bytes;
    descriptors[0].attribute = @bitCast(@as(u64, 8));
    try std.testing.expect(pages.page(0x7877f000) == null);
    descriptors[0].attribute = @bitCast(@as(u64, 0xf));
    try std.testing.expect(pages.page(audit.region_begin) == null);
    try std.testing.expectEqual(descriptor_missing, pages.descriptor(context.end).kind);
    interrupt.physical_start = 0x7877f000;
    try std.testing.expectEqual(descriptor_ambiguous, pages.descriptor(0x7877f000).kind);
    try std.testing.expect(pages.page(0x7877f000) == null);
}

fn tableDigest(bytes: usize, words: [*]const volatile u64) u64 {
    var digest: u64 = 14695981039346656037;
    for (0..bytes / 8) |index| digest = (digest ^ words[index]) *% 1099511628211;
    return digest;
}

fn flushedDigest(base: u64, bytes: usize) !u64 {
    const words: [*]const volatile u64 = @ptrFromInt(base);
    const digest = tableDigest(bytes, words);
    asm volatile ("mfence" ::: .{ .memory = true });
    var offset: usize = 0;
    while (offset < bytes) : (offset += 64) {
        asm volatile ("clflush (%[line])"
            :
            : [line] "r" (base + offset),
            : .{ .memory = true });
    }
    asm volatile ("mfence" ::: .{ .memory = true });
    if (digest == 0 or tableDigest(bytes, words) != digest) return error.ChangedPeerRoot;
    return digest;
}

pub fn sealClone(target: []align(page_bytes) efi.Page, count: usize, source_digest: u64) !Clone {
    if (target.len != audit.max_pages or count == 0 or count > target.len or source_digest == 0)
        return error.BadClone;
    for (target[count..]) |*page| @memset(page, 0);
    const base = @intFromPtr(target.ptr);
    return .{
        .tag = c.AIR_EFI_PEER_CLONE_TAG[0..8].*,
        .root = base, .digest = try flushedDigest(base, target.len * page_bytes),
        .source_digest = source_digest, .pages = @intCast(count), .padding = 0,
    };
}

/// Clone the same admitted snapshot into the reserved low arena. The caller
/// has run prepare(), which checks CPU cache-flush support.
pub fn prepareClone(bs: *Services, incumbent: PeerState, arenas: Arenas, sample: Lifetime) !Clone {
    const target = arenas[0] orelse return error.NoCloneArena;
    const scratch = arenas[1] orelse return error.NoCloneScratch;
    const base = @intFromPtr(target.ptr);
    const scratch_base = @intFromPtr(scratch.ptr);
    const bytes = audit.max_pages * page_bytes;
    const irta_page = incumbent.irta & ~@as(u64, page_bytes - 1);
    if (incumbent.status != c.AIR_EFI_PEER_FIRMWARE_GSTS or sample.writable != 0 or
        sample.arena[0] != base or sample.arena[1] != scratch_base or
        sample.audit_digest == 0 or sample.audit_pages == 0 or sample.audit_pages > audit.max_pages or
        target.len != audit.max_pages or scratch.len != audit.max_pages or
        base > 0x40000000 - bytes or scratch_base > 0x80000000 - bytes or
        (base < scratch_base + bytes and scratch_base < base + bytes))
        return error.UnverifiedCloneStorage;

    const info = try bs.getMemoryMapInfo();
    if (info.len > 4096 or info.descriptor_size < @sizeOf(Descriptor) or info.descriptor_size > 256 or
        info.descriptor_size % @alignOf(Descriptor) != 0) return error.BadMemoryMap;
    const memory = try bs.allocatePool(.loader_data, (info.len + 8) * info.descriptor_size);
    defer bs.freePool(memory.ptr) catch {};
    const map = try bs.getMemoryMap(memory);
    if (map.info.descriptor_size != info.descriptor_size) return error.BadMemoryMap;
    const pages: FirmwarePages = .{ .map = map, .incumbent = incumbent };
    for (sample.arena) |address| {
        const descriptor = pages.descriptorSpan(address, bytes);
        const attributes: efi.tables.MemoryDescriptorAttribute = @bitCast(descriptor.attributes);
        if (descriptor.kind != @intFromEnum(efi.tables.MemoryType.acpi_memory_nvs) or
            attributes.rp or attributes.wp or attributes.ro) return error.UnverifiedCloneStorage;
    }
    const irta = pages.descriptor(irta_page);
    if (irta.kind != @intFromEnum(efi.tables.MemoryType.reserved_memory_type) or
        irta.kind != sample.irta_type or irta.begin != sample.irta_begin or irta.end != sample.irta_end or
        irta.attributes != sample.irta_attributes) return error.ChangedCloneIrta;

    // FirmwarePages excludes both NVS arenas from the incumbent source windows.
    defer for (scratch) |*page| @memset(page, 0);
    const agaw: u5 = @truncate(@as(u64, air_peer_cap) >> 8);
    const output: [*]audit.Page = @ptrCast(target.ptr);
    const count = try audit.cloneTree(pages, incumbent.root, agaw, @ptrCast(scratch.ptr), base, output[0..target.len], .{
        .pages = sample.audit_pages,
        .digest = sample.audit_digest,
        .scratch = .{ .begin = scratch_base, .end = scratch_base + bytes },
        .interrupt = .{ .begin = irta_page, .end = irta_page + page_bytes },
    });
    return sealClone(target, count, sample.audit_digest);
}

pub fn prepare(bs: *Services, original_backing: u64, incumbent: PeerState) !Prepared {
    if (original_backing != 0x8c001000) return error.ForeignScanout;
    if (!c.air_efi_peer_incumbent_valid(&incumbent)) return error.ForeignPeerState;
    const features = asm volatile ("cpuid"
        : [features] "={edx}" (-> u32),
        : [leaf] "{eax}" (@as(u32, 1)),
        : .{ .eax = true, .ebx = true, .ecx = true });
    const cache = asm volatile ("cpuid"
        : [cache] "={ebx}" (-> u32),
        : [leaf] "{eax}" (@as(u32, 1)),
        : .{ .eax = true, .ecx = true, .edx = true });
    if (features & (1 << 19) == 0 or (cache >> 8) & 0xff != 8) return error.MissingCacheFlush;
    const max: [*]align(page_bytes) efi.Page = @ptrFromInt(c.AIR_EFI_PEER_TABLE_LIMIT - page_bytes);
    const pages = try bs.allocatePages(.{ .max_address = max }, .acpi_memory_nvs, arena_pages + 1);
    errdefer bs.freePages(pages) catch {};
    const root = @intFromPtr(pages.ptr);
    const bytes_reserved = pages.len * page_bytes;
    if (root > c.AIR_EFI_PEER_TABLE_LIMIT - bytes_reserved) return error.BadPeerRoot;
    const irta_page = incumbent.irta & ~@as(u64, page_bytes - 1);
    if ((incumbent.root >= root and incumbent.root - root < bytes_reserved) or
        (irta_page >= root and irta_page - root < bytes_reserved)) return error.IncumbentOverlap;
    for (pages) |*page| @memset(page, 0);
    const layout = c.struct_intel_peer_dma_layout{
        .arena = @ptrCast(pages.ptr),
        .arena_physical = root,
        .arena_pages = arena_pages,
        .scanout_begin = original_backing,
        .scanout_end = original_backing + c.AIR_BOOT_SCANOUT_PAGES * page_bytes,
    };
    const reserved = root + arena_pages * page_bytes;
    const used = c.intel_peer_dma_build_air_boot_identity(&layout, reserved, reserved + page_bytes);
    if (used == 0 or used > arena_pages) return error.BadPeerRoot;
    const digest = try flushedDigest(root, arena_pages * page_bytes);
    const receipt: *Receipt = @ptrCast(&pages[arena_pages]);
    receipt.* = .{ .tag = c.AIR_EFI_PEER_PREPARED_TAG[0..8].*, .root = root, .digest = digest, .original_backing = original_backing, .used = @intCast(used), .reserved = arena_pages + 1, .previous = incumbent };
    return .{ .pages = pages };
}
