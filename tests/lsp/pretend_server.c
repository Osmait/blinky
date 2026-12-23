// A language server that knows one language with few words, for the example of the terminal: `bad`
// is an error, and everything is defined in its first line. It says the same always.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BODY_MAX 65536U
#define TEXT_MAX 4096U

static char body[BODY_MAX]; // The last message of the client.
static char id[32];         // Its number, and the address that it is about.
static char address[1024];

// Says a message in two parts, where each `'` stands for a quote.
static void say(const char *first, const char *second) {
    static char text[TEXT_MAX];
    const int32_t bytes = snprintf(text, sizeof(text), "{'jsonrpc':'2.0',%s%s}", first, second);
    if (bytes < 0 || bytes >= (int32_t)sizeof(text)) exit(3);
    for (int32_t at = 0; at < bytes; at += 1) {
        if (text[at] == '\'') text[at] = '"';
    }
    (void)printf("Content-Length: %d\r\n\r\n%s", bytes, text);
    (void)fflush(stdout);
}

static void answer(const char *result) {
    char start[64];
    (void)snprintf(start, sizeof(start), "'id':%s,'result':", id);
    say(start, result);
}

// The letters after a key, up to the first one that is in `end`.
static void value_read(const char *key, const char *end, char *value, uint32_t value_max) {
    const char *at = strstr(body, key);
    value[0] = '\0';
    if (at == NULL) return;
    at += strlen(key);
    const size_t size = strcspn(at, end);
    if (size >= value_max) exit(4);
    memcpy(value, at, size);
    value[size] = '\0';
}

static bool message_read(void) {
    uint32_t bytes = 0;
    char line[256];
    while (fgets(line, sizeof(line), stdin) != NULL) {
        if (strncmp(line, "Content-Length: ", 16) == 0) {
            bytes = (uint32_t)strtoul(&line[16], NULL, 10);
        }
        if (strcmp(line, "\r\n") != 0) continue;
        if (bytes == 0 || bytes >= BODY_MAX || fread(body, 1, bytes, stdin) != bytes) return false;
        body[bytes] = '\0';
        value_read("\"id\":", ",}", id, sizeof(id));
        value_read("\"uri\":\"", "\"", address, sizeof(address));
        return true;
    }
    return false;
}

// Where `bad` is, if it is in the first line of a text that came whole.
static void problems_say(void) {
    char start[TEXT_MAX / 2U];
    char list[512] = "";
    const char *text = strstr(body, "\"text\":\"");
    const char *bad = text == NULL ? NULL : strstr(text, "bad");
    if (bad != NULL) {
        const uint32_t at = (uint32_t)(bad - text) - (uint32_t)strlen("\"text\":\"");
        (void)snprintf(list, sizeof(list),
            "{'severity':1,'message':'This is bad','range':{'start':{'line':0,'character':%u},"
            "'end':{'line':0,'character':%u}}}",
            at, at + 3U);
    }
    (void)snprintf(start, sizeof(start),
        "'method':'textDocument/publishDiagnostics','params':{'uri':'%s','diagnostics':[", address);
    char end[sizeof(list) + 8U];
    (void)snprintf(end, sizeof(end), "%s]}", list);
    say(start, end);
}

static void definition_say(void) {
    char where[TEXT_MAX / 2U];
    (void)snprintf(where, sizeof(where),
        "{'uri':'%s','range':{'start':{'line':0,'character':4},'end':{'line':0,'character':5}}}",
        address);
    answer(where);
}

static bool is_method(const char *name) {
    char key[128];
    (void)snprintf(key, sizeof(key), "\"method\":\"%s\"", name);
    return strstr(body, key) != NULL;
}

int main(void) {
    while (message_read()) {
        if (is_method("initialize")) {
            answer("{'capabilities':{'positionEncoding':'utf-8','textDocumentSync':1,"
                   "'hoverProvider':true,'definitionProvider':true,"
                   "'completionProvider':{'triggerCharacters':['.']}}}");
        } else if (is_method("textDocument/didOpen") || is_method("textDocument/didChange")) {
            problems_say();
        } else if (is_method("textDocument/completion")) {
            answer(
                "[{'label':'apple','kind':3},"
                "{'label':'apricot','kind':14,'additionalTextEdits':[{'newText':'use apricot;\\n',"
                "'range':{'start':{'line':0,'character':0},'end':{'line':0,'character':0}}}]},"
                "{'label':'around','kind':15,'insertTextFormat':2,"
                "'insertText':'around(${1:a}, ${2:b})$0'}]");
        } else if (is_method("textDocument/definition")) {
            definition_say();
        } else if (is_method("textDocument/hover")) {
            answer("{'contents':{'kind':'plaintext','value':'It is a fruit\\nor a word'}}");
        } else if (is_method("shutdown")) {
            answer("null");
        } else if (is_method("exit")) {
            return 0;
        }
    }
    return 5; // Nobody said goodbye.
}
