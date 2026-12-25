// Isolate PCI enumeration from the optional firmware image and GOP queries.
pub const pci_inventory_only = true;
pub const agents = @import("agents.zig");
pub const reportRefusal = @import("agent_native.zig").reportRefusal;
pub const main = @import("observer.zig").main;
