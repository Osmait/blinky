# The strictest warnings of each compiler, and what is turned off with its reason.
#
# They are errors only with BLK_WARNINGS_AS_ERRORS, which our presets turn on. Somebody who builds the
# library with a newer compiler is never stopped by a warning that did not exist before.
add_library(blinky_warnings INTERFACE)

if(CMAKE_C_COMPILER_ID MATCHES "Clang")
  target_compile_options(blinky_warnings INTERFACE
    -Weverything
    # C11 is the standard here: code that older ones do not accept is fine.
    -Wno-declaration-after-statement
    -Wno-pre-c11-compat
    # This is C. Nobody compiles it as C++, where a `void *` needs a cast.
    -Wno-implicit-void-ptr-cast
    # Padding is looked at in the sketch of each structure, not in every build.
    -Wno-padded
    # It marks every pointer arithmetic of C, so it says nothing.
    -Wno-unsafe-buffer-usage
    # A `switch` over an enum has every case and no default, so a new value is noticed.
    -Wno-switch-default
    -Wno-unknown-warning-option)
elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU") # Another compiler does not know these.
  target_compile_options(blinky_warnings INTERFACE
    -Wall -Wextra -Wpedantic
    -Walloca -Wcast-align=strict -Wcast-qual -Wconversion -Wdouble-promotion
    -Wduplicated-branches -Wduplicated-cond -Wformat=2 -Wlogical-op -Wmissing-prototypes
    -Wnull-dereference -Wold-style-definition -Wpointer-arith -Wshadow -Wsign-conversion
    -Wstrict-prototypes -Wswitch-enum -Wundef -Wvla -Wwrite-strings)
endif()

if(BLK_WARNINGS_AS_ERRORS)
  target_compile_options(blinky_warnings INTERFACE -Werror)
endif()
