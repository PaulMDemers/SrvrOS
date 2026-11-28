// OVMF-only fixture. Exercise the production receipt writer with a failed EFI service.
const efi = @import("std").os.uefi;
const audit = @import("audit");

fn locateFailure(
    _: efi.tables.LocateSearchType,
    _: ?*const efi.Guid,
    _: ?*const anyopaque,
    _: *usize,
    _: *[*]efi.Handle,
) callconv(efi.cc) efi.Status {
    return .device_error;
}

pub fn main() efi.Status {
    var services = (efi.system_table.boot_services orelse return .unsupported).*;
    services._locateHandleBuffer = locateFailure;
    audit.receipt(&services) catch return .device_error;
    return .success;
}
