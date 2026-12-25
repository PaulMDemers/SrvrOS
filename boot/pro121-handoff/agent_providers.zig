// Dedicated method-provider survey, with no controller path or EG2 walks.
pub const provider_survey = true;
pub const agents = @import("agents.zig");
pub const reportRefusal = @import("agent_native.zig").reportRefusal;
pub const main = @import("observer.zig").main;
