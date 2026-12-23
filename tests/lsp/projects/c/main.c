struct point {
    int x;
    int y;
};

/// Adds both sides.
static int point_sum(struct point point) {
    return point.x + point.y;
}

int main(void) {
    const struct point here = {.x = 1, .y = 2};
    return point_sum(here);
}
