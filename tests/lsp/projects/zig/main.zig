const Point = struct {
    x: i32,
    y: i32,
};

/// Adds both sides.
fn point_sum(point: Point) i32 {
    return point.x + point.y;
}

pub fn main() void {
    const here = Point{ .x = 1, .y = 2 };
    _ = point_sum(here);
}
