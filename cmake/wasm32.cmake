# WebAssembly without an operating system: no libc, no headers of one, nothing.
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR wasm32)
set(CMAKE_C_COMPILER clang)
set(CMAKE_C_COMPILER_TARGET wasm32-unknown-unknown)
# With SIMD, which every browser has since 2023: without it the vectors of `base` are done one number
# at a time, and a command over many lines takes twice as long.
set(CMAKE_C_FLAGS_INIT "-ffreestanding -nostdlib -msimd128 -mbulk-memory")
set(CMAKE_AR llvm-ar)
set(CMAKE_RANLIB llvm-ranlib)
set(CMAKE_NM llvm-nm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
