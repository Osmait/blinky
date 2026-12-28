#include "lsp/capabilities.h"

#include "base/assert.h"
#include "blinky.h"
#include "lsp/write.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static void say_yes(bk_lsp_write *write, const char *key) {
    BK_ASSERT(key != NULL);
    bk_lsp_write_key(write, key);
    bk_lsp_write_bool(write, true);
    BK_ASSERT(write->is_open);
}

static void say_open(bk_lsp_write *write, const char *key) {
    BK_ASSERT(key != NULL);
    bk_lsp_write_key(write, key);
    bk_lsp_write_mark(write, '{');
    BK_ASSERT(write->is_open);
}

static void say_close(bk_lsp_write *write) {
    BK_ASSERT(write->is_open);
    bk_lsp_write_mark(write, '}');
}

// A list of words with a space between them.
static void say_words(bk_lsp_write *write, const char *key, const char *list) {
    BK_ASSERT(list[0] != '\0');
    bk_lsp_write_key(write, key);
    bk_lsp_write_mark(write, '[');
    uint32_t start = 0;
    for (uint32_t at = 0;; at += 1) {
        if (list[at] != ' ' && list[at] != '\0') continue;
        BK_ASSERT(at > start);
        bk_lsp_write_text(write, (const uint8_t *)&list[start], at - start);
        start = at + 1U;
        if (list[at] == '\0') break;
    }
    bk_lsp_write_mark(write, ']');
}

// The numbers from 1.
static void say_numbers(bk_lsp_write *write, const char *key, uint32_t last) {
    BK_ASSERT(last > 0);
    bk_lsp_write_key(write, key);
    bk_lsp_write_mark(write, '[');
    for (uint32_t number = 1; number <= last; number += 1) bk_lsp_write_integer(write, number);
    bk_lsp_write_mark(write, ']');
    BK_ASSERT(write->is_open);
}

// Something that a server may add later.
static void say_feature(bk_lsp_write *write, const char *key) {
    say_open(write, key);
    say_yes(write, "dynamicRegistration");
    BK_ASSERT(write->is_open);
    BK_ASSERT(write->needs_comma);
}

static void say_feature_alone(bk_lsp_write *write, const char *key) {
    BK_ASSERT(key != NULL);
    say_feature(write, key);
    say_close(write);
    BK_ASSERT(write->needs_comma);
}

// What it asks for apart, once a person looks at it.
static void say_late(bk_lsp_write *write, const char *list) {
    BK_ASSERT(list != NULL);
    say_open(write, "resolveSupport");
    say_words(write, "properties", list);
    say_close(write);
    BK_ASSERT(write->needs_comma);
}

static void say_general(bk_lsp_write *write) {
    say_open(write, "general");
    // In the order in which they are wanted: with the first one no column is counted again.
    say_words(write, "positionEncodings", "utf-8 utf-16 utf-32");
    say_open(write, "staleRequestSupport");
    say_yes(write, "cancel");
    // Nothing is asked again by itself.
    bk_lsp_write_key(write, "retryOnContentModified");
    bk_lsp_write_mark(write, '[');
    bk_lsp_write_mark(write, ']');
    say_close(write);
    say_close(write);
    say_open(write, "window");
    say_yes(write, "workDoneProgress");
    say_open(write, "showMessage");
    say_open(write, "messageActionItem");
    say_yes(write, "additionalPropertiesSupport");
    say_close(write);
    say_close(write);
    say_open(write, "showDocument");
    say_yes(write, "support");
    say_close(write);
    say_close(write);
    BK_ASSERT(write->is_open);
    BK_ASSERT(write->needs_comma);
}

static void say_workspace(bk_lsp_write *write, bool asks_problems) {
    static const char *const refreshed[] = {
        "codeLens", "foldingRange", "inlayHint", "inlineValue", "semanticTokens"};
    BK_ASSERT(write->is_open);
    say_open(write, "workspace");
    say_yes(write, "applyEdit");
    say_yes(write, "configuration");
    say_yes(write, "workspaceFolders");
    say_open(write, "workspaceEdit");
    say_yes(write, "documentChanges");
    say_yes(write, "normalizesLineEndings");
    say_words(write, "resourceOperations", "create rename delete");
    bk_lsp_write_key(write, "failureHandling");
    bk_lsp_write_name(write, "abort");
    say_close(write);
    say_feature_alone(write, "didChangeConfiguration");
    say_feature_alone(write, "executeCommand");
    say_feature_alone(write, "textDocumentContent");
    say_feature(write, "didChangeWatchedFiles");
    say_yes(write, "relativePatternSupport");
    say_close(write);
    say_feature(write, "symbol");
    say_open(write, "symbolKind");
    say_numbers(write, "valueSet", 26);
    say_close(write);
    say_late(write, "location.range");
    say_close(write);
    say_feature(write, "fileOperations");
    say_yes(write, "didCreate");
    say_yes(write, "willCreate");
    say_yes(write, "didRename");
    say_yes(write, "willRename");
    say_yes(write, "didDelete");
    say_yes(write, "willDelete");
    say_close(write);
    for (uint32_t index = 0; index < sizeof(refreshed) / sizeof(refreshed[0]); index += 1) {
        say_open(write, refreshed[index]);
        say_yes(write, "refreshSupport");
        say_close(write);
    }
    if (asks_problems) {
        say_open(write, "diagnostics");
        say_yes(write, "refreshSupport");
        say_close(write);
    }
    say_close(write);
    BK_ASSERT(write->needs_comma);
}

static void say_completion(bk_lsp_write *write) {
    BK_ASSERT(write->is_open);
    say_feature(write, "completion");
    say_yes(write, "contextSupport");
    say_open(write, "completionItem");
    say_yes(write, "snippetSupport");
    say_yes(write, "commitCharactersSupport");
    say_yes(write, "deprecatedSupport");
    say_yes(write, "preselectSupport");
    say_yes(write, "insertReplaceSupport");
    say_yes(write, "labelDetailsSupport");
    say_words(write, "documentationFormat", "markdown plaintext");
    say_open(write, "tagSupport");
    say_numbers(write, "valueSet", 1);
    say_close(write);
    say_open(write, "insertTextModeSupport");
    say_numbers(write, "valueSet", 2);
    say_close(write);
    say_late(write, "documentation detail additionalTextEdits command");
    say_close(write);
    say_open(write, "completionItemKind");
    say_numbers(write, "valueSet", 25);
    say_close(write);
    say_open(write, "completionList");
    // Only what a `blk_proposal` has. An item goes back to the server alone, without the `data` of
    // the list, and an app looks for `commitCharacters` in the item.
    say_words(write, "itemDefaults", "editRange insertTextFormat insertTextMode");
    say_close(write);
    say_close(write);
    BK_ASSERT(write->needs_comma);
}

static void say_help(bk_lsp_write *write, bool asks_problems) {
    BK_ASSERT(write->is_open);
    say_feature(write, "hover");
    say_words(write, "contentFormat", "markdown plaintext");
    say_close(write);
    say_feature(write, "signatureHelp");
    say_yes(write, "contextSupport");
    say_open(write, "signatureInformation");
    say_words(write, "documentationFormat", "markdown plaintext");
    say_yes(write, "activeParameterSupport");
    say_open(write, "parameterInformation");
    say_yes(write, "labelOffsetSupport");
    say_close(write);
    say_close(write);
    say_close(write);
    say_feature(write, "documentSymbol");
    say_yes(write, "hierarchicalDocumentSymbolSupport");
    say_open(write, "symbolKind");
    say_numbers(write, "valueSet", 26);
    say_close(write);
    say_close(write);
    // A server sends these without being asked, so there is nothing to register.
    say_open(write, "publishDiagnostics");
    say_yes(write, "relatedInformation");
    say_yes(write, "versionSupport");
    say_yes(write, "codeDescriptionSupport");
    say_yes(write, "dataSupport");
    say_open(write, "tagSupport");
    say_numbers(write, "valueSet", 2);
    say_close(write);
    say_close(write);
    // A server that hears this may wait to be asked, and send nothing by itself.
    if (asks_problems) {
        say_feature(write, "diagnostic");
        say_yes(write, "relatedDocumentSupport");
        say_close(write);
    }
    BK_ASSERT(write->needs_comma);
}

static void say_edits(bk_lsp_write *write) {
    BK_ASSERT(write->is_open);
    say_open(write, "synchronization");
    say_yes(write, "willSave");
    say_yes(write, "willSaveWaitUntil");
    say_yes(write, "didSave");
    say_close(write);
    say_feature(write, "rename");
    say_yes(write, "prepareSupport");
    bk_lsp_write_key(write, "prepareSupportDefaultBehavior");
    bk_lsp_write_integer(write, 1);
    say_close(write);
    say_feature(write, "rangeFormatting");
    say_yes(write, "rangesSupport");
    say_close(write);
    say_feature(write, "codeAction");
    say_yes(write, "isPreferredSupport");
    say_yes(write, "disabledSupport");
    say_yes(write, "dataSupport");
    say_open(write, "codeActionLiteralSupport");
    say_open(write, "codeActionKind");
    say_words(write, "valueSet",
        "quickfix refactor refactor.extract refactor.inline refactor.move refactor.rewrite source "
        "source.organizeImports source.fixAll");
    say_close(write);
    say_close(write);
    say_late(write, "edit command");
    say_close(write);
    BK_ASSERT(write->needs_comma);
}

static void say_decorations(bk_lsp_write *write) {
    BK_ASSERT(write->is_open);
    say_feature(write, "codeLens");
    say_late(write, "command");
    say_close(write);
    say_feature(write, "documentLink");
    say_yes(write, "tooltipSupport");
    say_close(write);
    say_feature(write, "inlayHint");
    say_late(write, "tooltip textEdits label.tooltip label.location label.command");
    say_close(write);
    say_feature(write, "foldingRange");
    say_yes(write, "lineFoldingOnly");
    say_open(write, "foldingRangeKind");
    say_words(write, "valueSet", "comment imports region");
    say_close(write);
    say_close(write);
    say_feature(write, "semanticTokens");
    say_open(write, "requests");
    say_yes(write, "range");
    say_open(write, "full");
    say_yes(write, "delta");
    say_close(write);
    say_close(write);
    say_words(write, "tokenTypes",
        "namespace type class enum interface struct typeParameter parameter variable property "
        "enumMember event function method macro keyword modifier comment string number regexp "
        "operator decorator label");
    say_words(write, "tokenModifiers",
        "declaration definition readonly static deprecated abstract async modification "
        "documentation defaultLibrary");
    say_words(write, "formats", "relative");
    say_yes(write, "serverCancelSupport");
    say_yes(write, "augmentsSyntaxTokens");
    say_close(write);
    BK_ASSERT(write->needs_comma);
}

void bk_lsp_capabilities_write(bk_lsp_write *write, blk_piece experimental, bool asks_problems) {
    static const char *const linked[] = {
        "declaration", "definition", "implementation", "typeDefinition"};
    static const char *const alone[] = {"callHierarchy", "colorProvider", "documentHighlight",
        "formatting", "inlineCompletion", "inlineValue", "linkedEditingRange", "moniker",
        "onTypeFormatting", "references", "selectionRange", "typeHierarchy"};
    BK_ASSERT(write->is_open);
    bk_lsp_write_mark(write, '{');
    say_general(write);
    say_workspace(write, asks_problems);
    say_open(write, "textDocument");
    say_completion(write);
    say_help(write, asks_problems);
    say_edits(write);
    say_decorations(write);
    for (uint32_t index = 0; index < sizeof(linked) / sizeof(linked[0]); index += 1) {
        say_feature(write, linked[index]);
        say_yes(write, "linkSupport");
        say_close(write);
    }
    for (uint32_t index = 0; index < sizeof(alone) / sizeof(alone[0]); index += 1) {
        say_feature_alone(write, alone[index]);
    }
    say_close(write);
    say_open(write, "notebookDocument");
    say_feature_alone(write, "synchronization");
    say_close(write);
    if (experimental.text_bytes > 0) {
        bk_lsp_write_key(write, "experimental");
        bk_lsp_write_raw(write, experimental.text, experimental.text_bytes);
    }
    bk_lsp_write_mark(write, '}');
    BK_ASSERT(write->needs_comma);
}
