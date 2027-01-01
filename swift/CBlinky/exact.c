// The files whose numbers have to round once in each operation. The build in CMake gives them
// `-ffp-contract=off`, and a package that others install may not have flags of its own. Without it,
// clang joins a product and a sum in a computer of ARM.
#pragma STDC FP_CONTRACT OFF

#include "../../src/features/diff_join.c"
#include "../../src/features/diff_table.c"
#include "../../src/language/tint_forms.c"
#include "../../src/language/tint_write.c"
#include "../../src/language/tints.c"
