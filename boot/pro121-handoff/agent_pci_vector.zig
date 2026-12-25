// Disposable VM producer only. EFI PCI I/O is real, the display fingerprint is synthetic.
pub const pci_inventory_only = true;
pub const agents = @import("agents.zig");
pub const main = @import("vector.zig").main;
