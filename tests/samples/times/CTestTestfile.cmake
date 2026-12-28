# What CTest writes for three tests, of which one is close to its limit. See `cmake/times.cmake`.
add_test(quick_test "quick_test")
set_tests_properties(quick_test PROPERTIES  TIMEOUT "60" _BACKTRACE_TRIPLES "")
add_test(slow_test "slow_test")
set_tests_properties(slow_test PROPERTIES  ENVIRONMENT "A=1" TIMEOUT "60" _BACKTRACE_TRIPLES "")
add_test(long_test "long_test")
set_tests_properties(long_test PROPERTIES  TIMEOUT "240" _BACKTRACE_TRIPLES "")
