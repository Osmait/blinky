// `check_module.cmake` must reject it: an app may have a function with this name.
int ts_sample_name(void);

int ts_sample_name(void) {
    return 1;
}
