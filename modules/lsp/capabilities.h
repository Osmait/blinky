// What this client says that it can do, in `initialize`.
#pragma once

#include "lsp/write.h"

/// One value: the `capabilities` of the client.
void bk_lsp_capabilities_write(bk_lsp_write *write);
