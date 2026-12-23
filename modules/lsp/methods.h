// Written by oracle/lsp.mjs from the official list of version 3.18. Do not edit it.
//
// BK_LSP_METHOD(constant, name, is_request, from, capability): the capability is where the server
// says that it has it, or an empty text if the protocol does not say.
#pragma once

// clang-format off
#define BK_LSP_METHODS(BK_LSP_METHOD) \
    BK_LSP_METHOD(BLK_LSP_CANCEL_REQUEST, \
        "$/cancelRequest", false, BK_LSP_FROM_BOTH, \
        "") \
    BK_LSP_METHOD(BLK_LSP_LOG_TRACE, \
        "$/logTrace", false, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_PROGRESS, \
        "$/progress", false, BK_LSP_FROM_BOTH, \
        "") \
    BK_LSP_METHOD(BLK_LSP_SET_TRACE, \
        "$/setTrace", false, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_CALL_HIERARCHY_INCOMING_CALLS, \
        "callHierarchy/incomingCalls", true, BK_LSP_FROM_CLIENT, \
        "callHierarchyProvider") \
    BK_LSP_METHOD(BLK_LSP_CALL_HIERARCHY_OUTGOING_CALLS, \
        "callHierarchy/outgoingCalls", true, BK_LSP_FROM_CLIENT, \
        "callHierarchyProvider") \
    BK_LSP_METHOD(BLK_LSP_CLIENT_REGISTER_CAPABILITY, \
        "client/registerCapability", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_CLIENT_UNREGISTER_CAPABILITY, \
        "client/unregisterCapability", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_CODE_ACTION_RESOLVE, \
        "codeAction/resolve", true, BK_LSP_FROM_CLIENT, \
        "codeActionProvider.resolveProvider") \
    BK_LSP_METHOD(BLK_LSP_CODE_LENS_RESOLVE, \
        "codeLens/resolve", true, BK_LSP_FROM_CLIENT, \
        "codeLensProvider.resolveProvider") \
    BK_LSP_METHOD(BLK_LSP_COMPLETION_ITEM_RESOLVE, \
        "completionItem/resolve", true, BK_LSP_FROM_CLIENT, \
        "completionProvider.resolveProvider") \
    BK_LSP_METHOD(BLK_LSP_DOCUMENT_LINK_RESOLVE, \
        "documentLink/resolve", true, BK_LSP_FROM_CLIENT, \
        "documentLinkProvider.resolveProvider") \
    BK_LSP_METHOD(BLK_LSP_EXIT, \
        "exit", false, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_INITIALIZE, \
        "initialize", true, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_INITIALIZED, \
        "initialized", false, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_INLAY_HINT_RESOLVE, \
        "inlayHint/resolve", true, BK_LSP_FROM_CLIENT, \
        "inlayHintProvider.resolveProvider") \
    BK_LSP_METHOD(BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE, \
        "notebookDocument/didChange", false, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE, \
        "notebookDocument/didClose", false, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN, \
        "notebookDocument/didOpen", false, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE, \
        "notebookDocument/didSave", false, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_SHUTDOWN, \
        "shutdown", true, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_TELEMETRY_EVENT, \
        "telemetry/event", false, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_CODE_ACTION, \
        "textDocument/codeAction", true, BK_LSP_FROM_CLIENT, \
        "codeActionProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_CODE_LENS, \
        "textDocument/codeLens", true, BK_LSP_FROM_CLIENT, \
        "codeLensProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION, \
        "textDocument/colorPresentation", true, BK_LSP_FROM_CLIENT, \
        "colorProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_COMPLETION, \
        "textDocument/completion", true, BK_LSP_FROM_CLIENT, \
        "completionProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DECLARATION, \
        "textDocument/declaration", true, BK_LSP_FROM_CLIENT, \
        "declarationProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DEFINITION, \
        "textDocument/definition", true, BK_LSP_FROM_CLIENT, \
        "definitionProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC, \
        "textDocument/diagnostic", true, BK_LSP_FROM_CLIENT, \
        "diagnosticProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DID_CHANGE, \
        "textDocument/didChange", false, BK_LSP_FROM_CLIENT, \
        "textDocumentSync") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DID_CLOSE, \
        "textDocument/didClose", false, BK_LSP_FROM_CLIENT, \
        "textDocumentSync.openClose") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DID_OPEN, \
        "textDocument/didOpen", false, BK_LSP_FROM_CLIENT, \
        "textDocumentSync.openClose") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DID_SAVE, \
        "textDocument/didSave", false, BK_LSP_FROM_CLIENT, \
        "textDocumentSync.save") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DOCUMENT_COLOR, \
        "textDocument/documentColor", true, BK_LSP_FROM_CLIENT, \
        "colorProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT, \
        "textDocument/documentHighlight", true, BK_LSP_FROM_CLIENT, \
        "documentHighlightProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DOCUMENT_LINK, \
        "textDocument/documentLink", true, BK_LSP_FROM_CLIENT, \
        "documentLinkProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL, \
        "textDocument/documentSymbol", true, BK_LSP_FROM_CLIENT, \
        "documentSymbolProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE, \
        "textDocument/foldingRange", true, BK_LSP_FROM_CLIENT, \
        "foldingRangeProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_FORMATTING, \
        "textDocument/formatting", true, BK_LSP_FROM_CLIENT, \
        "documentFormattingProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_HOVER, \
        "textDocument/hover", true, BK_LSP_FROM_CLIENT, \
        "hoverProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_IMPLEMENTATION, \
        "textDocument/implementation", true, BK_LSP_FROM_CLIENT, \
        "implementationProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_INLAY_HINT, \
        "textDocument/inlayHint", true, BK_LSP_FROM_CLIENT, \
        "inlayHintProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION, \
        "textDocument/inlineCompletion", true, BK_LSP_FROM_CLIENT, \
        "inlineCompletionProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE, \
        "textDocument/inlineValue", true, BK_LSP_FROM_CLIENT, \
        "inlineValueProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_LINKED_EDITING_RANGE, \
        "textDocument/linkedEditingRange", true, BK_LSP_FROM_CLIENT, \
        "linkedEditingRangeProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_MONIKER, \
        "textDocument/moniker", true, BK_LSP_FROM_CLIENT, \
        "monikerProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING, \
        "textDocument/onTypeFormatting", true, BK_LSP_FROM_CLIENT, \
        "documentOnTypeFormattingProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_PREPARE_CALL_HIERARCHY, \
        "textDocument/prepareCallHierarchy", true, BK_LSP_FROM_CLIENT, \
        "callHierarchyProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME, \
        "textDocument/prepareRename", true, BK_LSP_FROM_CLIENT, \
        "renameProvider.prepareProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_PREPARE_TYPE_HIERARCHY, \
        "textDocument/prepareTypeHierarchy", true, BK_LSP_FROM_CLIENT, \
        "typeHierarchyProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS, \
        "textDocument/publishDiagnostics", false, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING, \
        "textDocument/rangeFormatting", true, BK_LSP_FROM_CLIENT, \
        "documentRangeFormattingProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING, \
        "textDocument/rangesFormatting", true, BK_LSP_FROM_CLIENT, \
        "documentRangeFormattingProvider.rangesSupport") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_REFERENCES, \
        "textDocument/references", true, BK_LSP_FROM_CLIENT, \
        "referencesProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_RENAME, \
        "textDocument/rename", true, BK_LSP_FROM_CLIENT, \
        "renameProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE, \
        "textDocument/selectionRange", true, BK_LSP_FROM_CLIENT, \
        "selectionRangeProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL, \
        "textDocument/semanticTokens/full", true, BK_LSP_FROM_CLIENT, \
        "semanticTokensProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA, \
        "textDocument/semanticTokens/full/delta", true, BK_LSP_FROM_CLIENT, \
        "semanticTokensProvider.full.delta") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE, \
        "textDocument/semanticTokens/range", true, BK_LSP_FROM_CLIENT, \
        "semanticTokensProvider.range") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP, \
        "textDocument/signatureHelp", true, BK_LSP_FROM_CLIENT, \
        "signatureHelpProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_TYPE_DEFINITION, \
        "textDocument/typeDefinition", true, BK_LSP_FROM_CLIENT, \
        "typeDefinitionProvider") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_WILL_SAVE, \
        "textDocument/willSave", false, BK_LSP_FROM_CLIENT, \
        "textDocumentSync.willSave") \
    BK_LSP_METHOD(BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL, \
        "textDocument/willSaveWaitUntil", true, BK_LSP_FROM_CLIENT, \
        "textDocumentSync.willSaveWaitUntil") \
    BK_LSP_METHOD(BLK_LSP_TYPE_HIERARCHY_SUBTYPES, \
        "typeHierarchy/subtypes", true, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_TYPE_HIERARCHY_SUPERTYPES, \
        "typeHierarchy/supertypes", true, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WINDOW_LOG_MESSAGE, \
        "window/logMessage", false, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WINDOW_SHOW_DOCUMENT, \
        "window/showDocument", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WINDOW_SHOW_MESSAGE, \
        "window/showMessage", false, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WINDOW_SHOW_MESSAGE_REQUEST, \
        "window/showMessageRequest", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CANCEL, \
        "window/workDoneProgress/cancel", false, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CREATE, \
        "window/workDoneProgress/create", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_APPLY_EDIT, \
        "workspace/applyEdit", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_CODE_LENS_REFRESH, \
        "workspace/codeLens/refresh", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_CONFIGURATION, \
        "workspace/configuration", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_DIAGNOSTIC, \
        "workspace/diagnostic", true, BK_LSP_FROM_CLIENT, \
        "diagnosticProvider.workspaceDiagnostics") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH, \
        "workspace/diagnostic/refresh", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_DID_CHANGE_CONFIGURATION, \
        "workspace/didChangeConfiguration", false, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES, \
        "workspace/didChangeWatchedFiles", false, BK_LSP_FROM_CLIENT, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_DID_CHANGE_WORKSPACE_FOLDERS, \
        "workspace/didChangeWorkspaceFolders", false, BK_LSP_FROM_CLIENT, \
        "workspace.workspaceFolders.changeNotifications") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_DID_CREATE_FILES, \
        "workspace/didCreateFiles", false, BK_LSP_FROM_CLIENT, \
        "workspace.fileOperations.didCreate") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_DID_DELETE_FILES, \
        "workspace/didDeleteFiles", false, BK_LSP_FROM_CLIENT, \
        "workspace.fileOperations.didDelete") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_DID_RENAME_FILES, \
        "workspace/didRenameFiles", false, BK_LSP_FROM_CLIENT, \
        "workspace.fileOperations.didRename") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_EXECUTE_COMMAND, \
        "workspace/executeCommand", true, BK_LSP_FROM_CLIENT, \
        "executeCommandProvider") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_FOLDING_RANGE_REFRESH, \
        "workspace/foldingRange/refresh", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_INLAY_HINT_REFRESH, \
        "workspace/inlayHint/refresh", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_INLINE_VALUE_REFRESH, \
        "workspace/inlineValue/refresh", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_SEMANTIC_TOKENS_REFRESH, \
        "workspace/semanticTokens/refresh", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_SYMBOL, \
        "workspace/symbol", true, BK_LSP_FROM_CLIENT, \
        "workspaceSymbolProvider") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT, \
        "workspace/textDocumentContent", true, BK_LSP_FROM_CLIENT, \
        "workspace.textDocumentContent") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT_REFRESH, \
        "workspace/textDocumentContent/refresh", true, BK_LSP_FROM_SERVER, \
        "") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_WILL_CREATE_FILES, \
        "workspace/willCreateFiles", true, BK_LSP_FROM_CLIENT, \
        "workspace.fileOperations.willCreate") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_WILL_DELETE_FILES, \
        "workspace/willDeleteFiles", true, BK_LSP_FROM_CLIENT, \
        "workspace.fileOperations.willDelete") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_WILL_RENAME_FILES, \
        "workspace/willRenameFiles", true, BK_LSP_FROM_CLIENT, \
        "workspace.fileOperations.willRename") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_WORKSPACE_FOLDERS, \
        "workspace/workspaceFolders", true, BK_LSP_FROM_SERVER, \
        "workspace.workspaceFolders") \
    BK_LSP_METHOD(BLK_LSP_WORKSPACE_SYMBOL_RESOLVE, \
        "workspaceSymbol/resolve", true, BK_LSP_FROM_CLIENT, \
        "workspaceSymbolProvider.resolveProvider")
// clang-format on
