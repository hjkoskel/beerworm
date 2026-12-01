const std = @import("std");

pub const GameSettings = struct {
    screen_width: i32 = 1024, //-w
    screen_height: i32 = 768, //-h

    lengthIncPerBeer: i32 = 80, //-i
    drunknessInc: f32 = 0.01, //fixd.

    sideMarginPixels: i32 = 50, //-ms
    topMarginPixels: i32 = 100, //-mt
    bottomMarginPixels: i32 = 50, // -mb
    bottomFontSize: i32 = 40, //-fb
    topFontSize: i32 = 100, //-ft

    beerWidthPixels: i32 = 60, //-b

    wormspeed: f32 = 1.85, //-ws
    wormturnstep: f32 = 0.04, //-wt
    wormwidth: f32 = 17, //-ww

    drunknessFactor: f32 = 6, //-d

    medkitVisibleTime: i64 = 8000, //-kt How long time visible
    medkitProbpability: f32 = 0.3, //-kp 1=100% on every beer drink
};

pub fn getSettingsFromCmdline() !GameSettings {
    var gpa = std.heap.GeneralPurposeAllocator(.{}){};
    const allocator = gpa.allocator();
    defer _ = gpa.deinit();

    var args = try std.process.argsWithAllocator(allocator);
    defer args.deinit();
    var result: GameSettings = .{};

    while (args.next()) |arg| {
        std.debug.print("{s}\n", .{arg});
        if (std.mem.startsWith(u8, arg, "-w=")) {
            result.screen_width = try std.fmt.parseInt(i32, arg[3..], 10);
        }
        if (std.mem.startsWith(u8, arg, "-h=")) {
            result.screen_height = try std.fmt.parseInt(i32, arg[3..], 10);
        }
        if (std.mem.startsWith(u8, arg, "-i=")) {
            result.lengthIncPerBeer = try std.fmt.parseInt(i32, arg[3..], 10);
        }

        if (std.mem.startsWith(u8, arg, "-ms=")) {
            result.sideMarginPixels = try std.fmt.parseInt(i32, arg[4..], 10);
        }
        if (std.mem.startsWith(u8, arg, "-mt=")) {
            result.topMarginPixels = try std.fmt.parseInt(i32, arg[4..], 10);
        }
        if (std.mem.startsWith(u8, arg, "-mb=")) {
            result.bottomMarginPixels = try std.fmt.parseInt(i32, arg[4..], 10);
        }

        if (std.mem.startsWith(u8, arg, "-fb=")) {
            result.bottomFontSize = try std.fmt.parseInt(i32, arg[4..], 10);
        }
        if (std.mem.startsWith(u8, arg, "-ft=")) {
            result.topFontSize = try std.fmt.parseInt(i32, arg[4..], 10);
        }

        if (std.mem.startsWith(u8, arg, "-b=")) {
            result.beerWidthPixels = try std.fmt.parseInt(i32, arg[3..], 10);
        }

        if (std.mem.startsWith(u8, arg, "-ws=")) {
            result.wormspeed = try std.fmt.parseFloat(f32, arg[4..]);
        }
        if (std.mem.startsWith(u8, arg, "-wt=")) {
            result.wormturnstep = try std.fmt.parseFloat(f32, arg[4..]);
        }
        if (std.mem.startsWith(u8, arg, "-ww=")) {
            result.wormwidth = try std.fmt.parseFloat(f32, arg[4..]);
        }

        if (std.mem.startsWith(u8, arg, "-d=")) {
            result.drunknessFactor = try std.fmt.parseFloat(f32, arg[3..]);
        }

        if (std.mem.startsWith(u8, arg, "-kt=")) {
            result.medkitVisibleTime = try std.fmt.parseInt(i64, arg[3..], 10);
        }
        if (std.mem.startsWith(u8, arg, "-kp=")) {
            result.medkitProbpability = try std.fmt.parseFloat(f32, arg[4..]);
        }
    }
    return result;
}
