const r = @cImport({
    @cInclude("raylib.h");
    @cInclude("raymath.h");
});
const std = @import("std");

pub const GameState = struct {
    score: i32 = 0,
    maxDrunkness: f32 = 0.0,
    beerPosition: r.Vector2 = undefined,
    medkitPosition: r.Vector2 = undefined,
    medkitAppeared: i64 = 0,
    beerIndexNow: usize = 0,

    pub fn init(screen_width: i32, screen_height: i32) GameState {
        var gs: GameState = .{};
        gs.beerPosition = .{ .x = @as(f32, @floatFromInt(screen_width)) / 2, .y = @as(f32, @floatFromInt(screen_height)) / 2.0 };
        gs.medkitPosition = .{ .x = @as(f32, @floatFromInt(screen_width)) / 2, .y = @as(f32, @floatFromInt(screen_height)) / 2 };
        return gs;
    }
};
