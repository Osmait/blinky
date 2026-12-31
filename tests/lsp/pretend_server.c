// A language server that knows one language with few words, for the example of the terminal: `bad`
// is an error, and everything is defined in its first line. It says the same always. A client that
// says that it can ask for the errors gets none by itself, as with some real ones. With `changes`
// it wants only what changes in the text, and then the client keeps a snapshot. With `long` it has
// a lot to say of each name, and its proposals bring many other edits. With `large` its proposal
// brings one of nearly a megabyte, and with `where` it says the address of the file. With `deaf` it
// stops reading once a file is open, and does not end. With `files` it ends if whoever started it
// left one of its pipes open twice. With `chatty` it says something for ever once a file is open.
// With `settings` it asks for many of them before it says what a name is, and how many came.
// With `far` a name is defined in another file, whose address is long. With `many` and a number it
// formats with an edit in each one of so many lines, and renames so many letters of the first one.
// With `imports` it says what else a proposal changes only when it is asked for that one, so many
// milliseconds later, and as rust-analyzer it says nothing if the text is another one by then.
#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define BODY_MAX 16777216U
#define TEXT_MAX 4096U
#define SAID_MAX 8388608U
#define LOG_BYTES 1048576U
#define LONG_BYTES 20480
#define LARGE_BYTES 900000
#define SETTINGS 300U
#define OTHERS 250U // Proposals, of so many edits each.
#define OTHER_EDITS 17U

static char body[BODY_MAX]; // The last message of the client.
static char id[32];         // Its number, and the address that it is about.
static char address[1024];
static char last_address[1024]; // Of the last message that had one.
static bool waits_to_be_asked;  // The client says that it asks for what is wrong.
static char version[32];        // Of the text that it has.

// The proposal that somebody asked for whole, until it is said.
static struct {
    char id[sizeof(id)]; // Empty if there is none.
    char label[64];
    char version[sizeof(version)];
} whole;

// Says a message in two parts, where each `'` stands for a quote.
static void say(const char *first, const char *second) {
    static char text[SAID_MAX];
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
        if (address[0] != '\0') memcpy(last_address, address, sizeof(address));
        return true;
    }
    return false;
}

// Where `bad` is, if it is in the first line of a text that came whole.
static void problems_say(void) {
    if (waits_to_be_asked) return;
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

static void definition_say(bool is_far) {
    char where[TEXT_MAX / 2U];
    if (is_far) {
        static const char folder[] = "a_folder/";
        static const char end[] = "'range':{'start':{'line':1233,'character':4},"
                                  "'end':{'line':1233,'character':5}}}";
        int32_t at = snprintf(where, sizeof(where), "{'uri':'file:///");
        for (uint32_t depth = 0; depth < 20U; depth += 1) {
            at += snprintf(&where[at], sizeof(where) - (size_t)at, "%s", folder);
        }
        (void)snprintf(&where[at], sizeof(where) - (size_t)at, "header.h',%s", end);
        answer(where);
        return;
    }
    (void)snprintf(where, sizeof(where),
        "{'uri':'%s','range':{'start':{'line':0,'character':4},'end':{'line':0,'character':5}}}",
        address);
    answer(where);
}

// The first letter of this file, and of `two.c` beside it, has another text.
static void rename_say(void) {
    char name[64];
    char edits[256];
    char changes[TEXT_MAX / 2U];
    const char *end = strrchr(address, '/');
    if (end == NULL) exit(5);
    value_read("\"newName\":\"", "\"", name, sizeof(name));
    (void)snprintf(edits, sizeof(edits),
        "[{'newText':'%s','range':{'start':{'line':0,'character':0},"
        "'end':{'line':0,'character':1}}}]",
        name);
    (void)snprintf(changes, sizeof(changes), "{'changes':{'%s':%s,'%.*s/two.c':%s}}", address,
        edits, (int32_t)(end - address), address, edits);
    answer(changes);
}

// Two blanks at the start of each line, or another name for every second letter of the first one.
static void many_say(uint32_t count, bool is_rename) {
    static char all[SAID_MAX - 64U];
    char name[64] = "  ";
    size_t at = 0;
    if (is_rename) {
        value_read("\"newName\":\"", "\"", name, sizeof(name));
        at = (size_t)snprintf(all, sizeof(all), "{'changes':{'%s':", address);
    }
    all[at++] = '[';
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t line = is_rename ? 0 : index;
        const uint32_t start = is_rename ? 2U * index : 0;
        at += (size_t)snprintf(&all[at], sizeof(all) - at,
            "%s{'newText':'%s','range':{'start':{'line':%u,'character':%u},"
            "'end':{'line':%u,'character':%u}}}",
            index == 0 ? "" : ",", name, line, start, line, is_rename ? start + 1U : start);
        if (at >= sizeof(all) - TEXT_MAX) exit(10);
    }
    (void)snprintf(&all[at], sizeof(all) - at, "%s", is_rename ? "]}}" : "]");
    answer(all);
}

static void references_say(void) {
    char places[TEXT_MAX];
    (void)snprintf(places, sizeof(places),
        "[{'uri':'%s','range':{'start':{'line':1,'character':2},'end':{'line':1,'character':3}}},"
        "{'uri':'%s','range':{'start':{'line':0,'character':0},'end':{'line':0,'character':1}}}]",
        address, address);
    answer(places);
}

// A command makes the server edit the file by itself, before it answers.
static void command_do(void) {
    char where[512];
    char edit[TEXT_MAX / 2U];
    value_read("\"arguments\":[\"", "\"", where, sizeof(where));
    (void)snprintf(edit, sizeof(edit),
        "'params':{'edit':{'changes':{'%s':[{'newText':'done ','range':{"
        "'start':{'line':0,'character':0},'end':{'line':0,'character':0}}}]}}}",
        where);
    say("'id':900,'method':'workspace/applyEdit',", edit);
    answer("null");
}

static void actions_say(void) {
    char list[TEXT_MAX / 2U];
    const bool has_problem = strstr(body, "This is bad") != NULL;
    (void)snprintf(list, sizeof(list),
        "[%s{'title':'Say done','command':{'title':'Say done','command':'say',"
        "'arguments':['%s']}}]",
        has_problem ? "{'title':'Make it good','kind':'quickfix'}," : "", address);
    answer(list);
}

// The answer to an action without its edit: it is the only one that is asked again.
static void action_say(void) {
    char action[TEXT_MAX / 2U];
    (void)snprintf(action, sizeof(action),
        "{'title':'Make it good','edit':{'changes':{'%s':[{'newText':'good','range':{"
        "'start':{'line':0,'character':2},'end':{'line':0,'character':5}}}]}}}",
        last_address);
    answer(action);
}

static bool is_method(const char *name) {
    char key[128];
    (void)snprintf(key, sizeof(key), "\"method\":\"%s\"", name);
    return strstr(body, key) != NULL;
}

// What somebody asks by hand.
static void asked_answer(void) {
    if (is_method("textDocument/rename")) {
        rename_say();
    } else if (is_method("textDocument/references")) {
        references_say();
    } else if (is_method("textDocument/codeAction")) {
        actions_say();
    } else if (is_method("codeAction/resolve")) {
        action_say();
    } else if (is_method("workspace/executeCommand")) {
        command_do();
    } else if (is_method("textDocument/formatting")) {
        answer("[{'newText':'\\n','range':{'start':{'line':0,'character':1},"
               "'end':{'line':0,'character':2}}}]");
    } else if (is_method("textDocument/signatureHelp")) {
        answer("{'activeSignature':1,'activeParameter':0,'signatures':[{'label':'pick()'},"
               "{'label':'pick(int which)','parameters':[{'label':[5,14]}]}]}");
    } else if (is_method("textDocument/documentSymbol")) {
        answer("[{'name':'orchard','kind':23,'range':{'start':{'line':0,'character':0},"
               "'end':{'line':1,'character':0}},'selectionRange':{'start':{'line':1,'character':1},"
               "'end':{'line':1,'character':2}},'children':[{'name':'pear','kind':8,"
               "'range':{'start':{'line':0,'character':3},'end':{'line':0,'character':4}},"
               "'selectionRange':{'start':{'line':0,'character':3},"
               "'end':{'line':0,'character':4}}}]}]");
    }
}

static void hover_say(bool is_long, bool says_where, bool gives_orders) {
    if (gives_orders) {
        answer("{'contents':'struct {\\n\\tX int\\n\\u001b]0;owned\\u0007}'}");
        return;
    }
    if (says_where) {
        char where[TEXT_MAX / 2U];
        (void)snprintf(where, sizeof(where), "{'contents':'It is in %s'}", address);
        answer(where);
        return;
    }
    if (!is_long) {
        answer("{'contents':{'kind':'plaintext','value':'It is a fruit\\nor a word'}}");
        return;
    }
    static char words[LONG_BYTES + 64];
    (void)snprintf(words, sizeof(words), "{'contents':'It is long\\n%0*d'}", LONG_BYTES, 0);
    answer(words);
}

// Asks for its settings, and says how many the client answered.
static void settings_say(void) {
    static char question[SETTINGS * sizeof("{'section':'one'},") + 64U];
    char asked[sizeof(id)];
    memcpy(asked, id, sizeof(id));
    (void)snprintf(question, sizeof(question), "'params':{'items':[");
    for (uint32_t index = 0; index < SETTINGS; index += 1) {
        const char *item = index == 0 ? "{'section':'one'}" : ",{'section':'one'}";
        (void)strncat(question, item, sizeof(question) - strlen(question) - 1U);
    }
    (void)strncat(question, "]}", sizeof(question) - strlen(question) - 1U);
    say("'id':7001,'method':'workspace/configuration',", question);
    do {
        if (!message_read()) exit(6);
    } while (strcmp(id, "7001") != 0);
    uint32_t count = 0;
    for (const char *at = strstr(body, "null"); at != NULL; at = strstr(at + 1, "null")) count += 1;
    memcpy(id, asked, sizeof(id));
    char words[64];
    (void)snprintf(words, sizeof(words), "{'contents':'It got %u settings'}", count);
    answer(words);
}

// `last` has as many edits as the ones before it, and two of the ones of `wrong` are over the same
// letter.
static void many_proposals_say(void) {
    static char list[SAID_MAX - 64U];
    static const char edit[] = "{'newText':'use %u;\\n','range':{'start':{'line':0,'character':0},"
                               "'end':{'line':0,'character':0}}}";
    static const char over[] = "{'newText':'','range':{'start':{'line':0,'character':0},"
                               "'end':{'line':0,'character':1}}}";
    size_t at = (size_t)snprintf(
        list, sizeof(list), "[{'label':'wrong','additionalTextEdits':[%s,%s]}", over, over);
    for (uint32_t index = 0; index <= OTHERS; index += 1) {
        at += (size_t)snprintf(&list[at], sizeof(list) - at,
            ",{'label':'%s%u','additionalTextEdits':[", index == OTHERS ? "last" : "other", index);
        for (uint32_t one = 0; one < OTHER_EDITS; one += 1) {
            if (one > 0) list[at++] = ',';
            at += (size_t)snprintf(&list[at], sizeof(list) - at, edit, one);
        }
        at += (size_t)snprintf(&list[at], sizeof(list) - at, "]}");
        if (at >= sizeof(list) - TEXT_MAX) exit(6);
    }
    (void)snprintf(&list[at], sizeof(list) - at, "]");
    answer(list);
}

static void large_proposal_say(void) {
    static char list[LARGE_BYTES + 256];
    (void)snprintf(list, sizeof(list),
        "[{'label':'large','additionalTextEdits':[{'newText':'%0*d',"
        "'range':{'start':{'line':0,'character':0},'end':{'line':0,'character':0}}}]}]",
        LARGE_BYTES, 0);
    answer(list);
}

static void proposals_say(void) {
    answer("[{'label':'apple','kind':3},"
           "{'label':'apricot','kind':14,'additionalTextEdits':[{'newText':'use apricot;\\n',"
           "'range':{'start':{'line':0,'character':0},'end':{'line':0,'character':0}}}]},"
           "{'label':'around','kind':15,'insertTextFormat':2,"
           "'insertText':'around(${1:a}, ${2:b})$0'}]");
}

// Their other edits are for later. The version is the one of the text that they are for.
static void short_proposals_say(void) {
    char list[512];
    (void)snprintf(list, sizeof(list),
        "[{'label':'apple','kind':3,'data':{'version':%s}},"
        "{'label':'apricot','kind':14,'data':{'version':%s}}]",
        version, version);
    answer(list);
}

static void whole_keep(void) {
    memcpy(whole.id, id, sizeof(id));
    value_read("\"label\":\"", "\"", whole.label, sizeof(whole.label));
    value_read("\"version\":", ",}", whole.version, sizeof(whole.version));
}

static void whole_say(void) {
    char start[64];
    char item[512];
    const bool has_edits = strcmp(whole.version, version) == 0 &&
                           strcmp(whole.label, "apricot") == 0;
    (void)snprintf(item, sizeof(item), "{'label':'%s'%s}", whole.label,
        has_edits ? ",'additionalTextEdits':[{'newText':'use apricot;\\n',"
                    "'range':{'start':{'line':0,'character':0},'end':{'line':0,'character':0}}}]"
                  : "");
    (void)snprintf(start, sizeof(start), "'id':%s,'result':", whole.id);
    whole.id[0] = '\0';
    say(start, item);
}

// Whether the client says something before the proposal has to be said.
static bool whole_waits(int milliseconds) {
    struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};
    return whole.id[0] == '\0' || poll(&input, 1, milliseconds) != 0;
}

static void offers_say(bool wants_changes, bool has_imports) {
    char offers[TEXT_MAX / 2U];
    (void)snprintf(offers, sizeof(offers),
        "{'capabilities':{'positionEncoding':'utf-8','textDocumentSync':%d,"
        "'hoverProvider':true,'definitionProvider':true,'renameProvider':true,"
        "'referencesProvider':true,'documentSymbolProvider':true,"
        "'documentFormattingProvider':true,"
        "'codeActionProvider':{'resolveProvider':true},"
        "'executeCommandProvider':{'commands':['say']},"
        "'signatureHelpProvider':{'triggerCharacters':['(']},"
        "'completionProvider':{'resolveProvider':%s,'triggerCharacters':['.']}}}",
        wants_changes ? 2 : 1, has_imports ? "true" : "false");
    answer(offers);
}

// Whether another number names the input, the output or the errors of this program.
static bool has_leaks(void) {
    for (int own = 0; own < 3; own += 1) {
        struct stat first;
        if (fstat(own, &first) != 0) return true;
        for (int file = 3; file < 64; file += 1) {
            struct stat other;
            if (fstat(file, &other) != 0) continue;
            if (other.st_dev == first.st_dev && other.st_ino == first.st_ino) return true;
        }
    }
    return false;
}

// As one that repeats an error in its log. Many in each write, so nobody finds the pipe empty.
static _Noreturn void log_repeat(void) {
    static const char params[] = "'method':'window/logMessage','params':{'type':1,'message':'no'}";
    static char pipe_buffer[LOG_BYTES];
    if (setvbuf(stdout, pipe_buffer, _IOFBF, sizeof(pipe_buffer)) != 0) exit(9);
    static char line[128];
    const int32_t bytes = snprintf(line, sizeof(line), "{'jsonrpc':'2.0',%s}", params);
    for (int32_t at = 0; at < bytes; at += 1) {
        if (line[at] == '\'') line[at] = '"';
    }
    while (printf("Content-Length: %d\r\n\r\n%s", bytes, line) > 0) continue;
    exit(8); // Nobody reads it any more.
}

int main(int argc, char **argv) {
    const bool wants_changes = argc > 1 && strcmp(argv[1], "changes") == 0;
    const bool is_long = argc > 1 && strcmp(argv[1], "long") == 0;
    const bool is_large = argc > 1 && strcmp(argv[1], "large") == 0;
    const bool says_where = argc > 1 && strcmp(argv[1], "where") == 0;
    const bool gives_orders = argc > 1 && strcmp(argv[1], "orders") == 0;
    const bool is_deaf = argc > 1 && strcmp(argv[1], "deaf") == 0;
    const bool is_far = argc > 1 && strcmp(argv[1], "far") == 0;
    const bool has_settings = argc > 1 && strcmp(argv[1], "settings") == 0;
    const bool is_chatty = argc > 1 && strcmp(argv[1], "chatty") == 0;
    const uint32_t many = argc > 2 && strcmp(argv[1], "many") == 0
                              ? (uint32_t)strtoul(argv[2], NULL, 10)
                              : 0;
    const bool has_imports = argc > 1 && strcmp(argv[1], "imports") == 0;
    const int whole_ms = has_imports && argc > 2 ? (int)strtoul(argv[2], NULL, 10) : 0;
    if (argc > 1 && strcmp(argv[1], "files") == 0 && has_leaks()) return 7;
    // What came is all in `body`, so that nothing waits where `poll` does not see it.
    if (has_imports && setvbuf(stdin, NULL, _IONBF, 0) != 0) return 9;
    for (;;) {
        while (!whole_waits(whole_ms)) whole_say();
        if (!message_read()) break;
        if (is_method("initialize")) {
            waits_to_be_asked = strstr(body, "\"diagnostic\":") != NULL;
            offers_say(wants_changes, has_imports);
        } else if (is_method("textDocument/didOpen") || is_method("textDocument/didChange")) {
            value_read("\"version\":", ",}", version, sizeof(version));
            // Before it says anything: who hears it may write at once.
            if (is_deaf) (void)close(0);
            problems_say();
            if (is_chatty) log_repeat();
            if (is_deaf) {
                (void)sleep(60); // Somebody ends it long before.
                return 8;
            }
        } else if (is_method("textDocument/completion")) {
            if (is_long) many_proposals_say();
            if (is_large) large_proposal_say();
            if (has_imports) short_proposals_say();
            if (!is_long && !is_large && !has_imports) proposals_say();
        } else if (is_method("completionItem/resolve")) {
            if (whole.id[0] != '\0') whole_say();
            whole_keep();
        } else if (is_method("$/cancelRequest")) {
            if (whole.id[0] != '\0') whole_say();
        } else if (is_method("textDocument/definition")) {
            definition_say(is_far);
        } else if (is_method("textDocument/hover")) {
            if (has_settings) settings_say();
            if (!has_settings) hover_say(is_long, says_where, gives_orders);
        } else if (is_method("shutdown")) {
            answer("null");
        } else if (is_method("exit")) {
            return 0;
        } else if (many > 0 && is_method("textDocument/rename")) {
            many_say(many, true);
        } else if (many > 0 && is_method("textDocument/formatting")) {
            many_say(many, false);
        } else {
            asked_answer();
        }
    }
    return 5; // Nobody said goodbye.
}
