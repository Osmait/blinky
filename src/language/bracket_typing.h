// The two questions of typing (`edit/brackets.h`), asked to the brackets of the document.
#pragma once

#include "edit/brackets.h"

typedef struct bk_bracket_pairs bk_bracket_pairs;

bk_brackets_index bk_bracket_typing_index(bk_bracket_pairs *pairs);
