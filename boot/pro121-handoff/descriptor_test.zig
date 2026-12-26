test "bracketed legacy observer, descriptor coverage, drift, cleanup and redaction" {
    try @import("legacy_integration_sim.zig").exerciseMaps();
}
