// Breaks a rule on purpose. `cmake/lint.cmake` checks that it is rejected.
static int BadName(void) {
    return 0;
}

int main(void) {
    return BadName();
}
