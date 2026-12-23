struct Point {
    x: i32,
    y: i32,
}

/// Adds both sides.
fn point_sum(point: Point) -> i32 {
    point.x + point.y
}

fn main() {
    let here = Point { x: 1, y: 2 };
    let _ = point_sum(here);
}
