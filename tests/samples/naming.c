// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
static int BadName(void) {
    return 0;
}

int main(void) {
    return BadName();
}
