// Tools a game registers, called by the tests' own client: the schema an agent reads, arguments taken and refused,
// answers written, a call that takes many frames or is given up, and what a tool's author gets wrong (architecture.md,
// MCP: Offering a tool, When a tool runs, and Testing).

#define _DEFAULT_SOURCE // the sockets', under -std=c23

#include "cog.h"
#include "test.h"

#include <locale.h>
#include <math.h>
#include <string.h>

#if !defined(__wasm__)

#include "mcp/builtin/calls.h"
#include "mcp/game.h"

#define META                                                                                                           \
    "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\","                                           \
    "\"io.modelcontextprotocol/clientCapabilities\":{}}"
#define NEWER_HEADERS HOST "MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: tools/call\r\n"

// ---- a tool of each type of parameter, which answers with what it was given

static const char *const terrains[] = {"grass", "deep \"water\""};
static const cog_mcp_parameter tag_parameters[] = {{.name = "tag", .type = COG_MCP_STRING}};
static const cog_mcp_parameter item_parameters[] = {
    {.name = "x", .type = COG_MCP_NUMBER, .is_required = true},
    {.name = "tags", .type = COG_MCP_LIST, .parameters = tag_parameters, .parameter_count = 1},
};
static const cog_mcp_parameter echo_parameters[] = {
    {.name = "id", .type = COG_MCP_NUMBER, .description = "The unit's id.", .is_required = true},
    {.name = "text", .type = COG_MCP_STRING},
    {.name = "flag", .type = COG_MCP_BOOL},
    {.name = "terrain", .type = COG_MCP_CHOICE, .choices = terrains, .choice_count = 2},
    {.name = "units",
     .type = COG_MCP_LIST,
     .description = "Some units.",
     .parameters = item_parameters,
     .parameter_count = 2},
};

static int echo_count;

static bool echo(void *payload, void *state, cog_mcp_call call) {
    ++*(int *)payload;
    if (state) printf("a tool that keeps no state is given one\n");
    mcp_api->call_write_number(call, "id", mcp_api->call_get_number(call, "id", -1));
    if (mcp_api->call_has_argument(call, "text"))
        mcp_api->call_write_string(call, "text", mcp_api->call_get_string(call, "text", nullptr));
    mcp_api->call_write_bool(call, "flag", mcp_api->call_get_bool(call, "flag", true));
    mcp_api->call_write_number(call, "terrain", mcp_api->call_get_choice(call, "terrain", 7));
    mcp_api->call_begin_list(call, "units");
    for (uint32_t i = 0; i < mcp_api->call_get_count(call, "units"); i++) {
        cog_mcp_call unit = mcp_api->call_get_item(call, "units", i);
        mcp_api->call_begin_object(call, nullptr);
        mcp_api->call_write_number(call, "x", mcp_api->call_get_number(unit, "x", -1));
        for (uint32_t j = 0; j < mcp_api->call_get_count(unit, "tags"); j++)
            mcp_api->call_write_string(
                call, "tag", mcp_api->call_get_string(mcp_api->call_get_item(unit, "tags", j), "tag", nullptr));
        mcp_api->call_end_object(call);
    }
    mcp_api->call_end_list(call);
    return true;
}

static bool fail_always(void *, void *, cog_mcp_call call) {
    mcp_api->call_write_number(call, "health", 1);
    return mcp_api->call_fail(call, "no unit has this \"id\"");
}

static void register_echo(void) {
    // The tool of the same name before it is replaced, in its place.
    char name[] = "echo";
    mcp_api->tool_register(&(cog_mcp_tool_desc){.name = name, .description = "Fails.", .call = fail_always});
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "fail", .description = "Always \"fails\".", .call = fail_always, .is_read_only = true});
    mcp_api->tool_register(&(cog_mcp_tool_desc){.name = name,
                                                .description = "Says what it was given.",
                                                .parameters = echo_parameters,
                                                .parameter_count = 5,
                                                .call = echo,
                                                .payload = &echo_count});
    name[0] = 'E'; // the game's own again
}

TEST_WITH_TOOLS(an_agent_reads_each_tool_with_the_schema_of_its_parameters, register_echo) {
    client agent;
    CHECK(open_client(&agent, port));
    static const char body[] = REQUEST("1", "tools/list", "");
    CHECK_EQ_INT(200, post(&agent, HOST, body, sizeof body - 1));
    CHECK_EQ_STR(
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"tools\":["
        "{\"name\":\"echo\",\"description\":\"Says what it was given.\",\"inputSchema\":{"
        "\"type\":\"object\",\"properties\":{"
        "\"id\":{\"type\":\"number\",\"description\":\"The unit's id.\"},"
        "\"text\":{\"type\":\"string\"},"
        "\"flag\":{\"type\":\"boolean\"},"
        "\"terrain\":{\"type\":\"string\",\"enum\":[\"grass\",\"deep \\\"water\\\"\"]},"
        "\"units\":{\"type\":\"array\",\"description\":\"Some units.\",\"items\":{\"type\":\"object\",\"properties\":{"
        "\"x\":{\"type\":\"number\"},"
        "\"tags\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{\"tag\":{\"type\":\"string\"}},"
        "\"additionalProperties\":false}}},"
        "\"required\":[\"x\"],\"additionalProperties\":false}}},"
        "\"required\":[\"id\"],\"additionalProperties\":false},\"annotations\":{\"readOnlyHint\":false}},"
        "{\"name\":\"fail\",\"description\":\"Always \\\"fails\\\".\",\"inputSchema\":{\"type\":\"object\","
        "\"properties\":{},\"additionalProperties\":false},\"annotations\":{\"readOnlyHint\":true}}]}}",
        agent.body);
}

// ---- calls

#define ECHO(arguments) CALL("\"name\":\"echo\",\"arguments\":" arguments)
#define DEFAULTS "\"flag\":true,\"terrain\":7,\"units\":[]"

static const struct {
    const char *what, *headers, *body;
    int status;
    bool has_failed;
    const char *result; // how it begins, but for the update's number
} calls[] = {
    {"a required argument alone", HOST, ECHO("{\"id\":3}"), 200, false, "{\"id\":3," DEFAULTS ",\"update\":"},
    {"every argument", HOST,
     ECHO("{\"units\":[{\"x\":1},{\"tags\":[{\"tag\":\"a\"},{}],\"x\":-2.5}], \"terrain\":\"deep \\\"water\\\"\" ,"
          "\"flag\":false,\"te\\u0078t\":\"\\u00e9\\n\\\"\",\"id\":0}"),
     200, false,
     "{\"id\":0,\"text\":\"\xc3\xa9\\n\\\"\",\"flag\":false,\"terrain\":1,\"units\":[{\"x\":1},"
     "{\"x\":-2.5,\"tag\":\"a\",\"tag\":null}],\"update\":"},
    {"a null, as none given", HOST, ECHO("{\"id\":3,\"text\":null,\"units\":null}"), 200, false,
     "{\"id\":3," DEFAULTS ",\"update\":"},
    {"an argument given twice", HOST, ECHO("{\"id\":3,\"text\":\"a\",\"id\":4,\"text\":\"b\"}"), 200, false,
     "{\"id\":4,\"text\":\"b\"," DEFAULTS},
    {"a fraction", HOST, ECHO("{\"id\":0.1}"), 200, false, "{\"id\":0.1,"},
    {"an exponent", HOST, ECHO("{\"id\":-0.5E+10}"), 200, false, "{\"id\":-5000000000,"},
    {"the most digits", HOST, ECHO("{\"id\":0.30000000000000004}"), 200, false, "{\"id\":0.30000000000000004,"},
    {"the largest number", HOST, ECHO("{\"id\":1.7976931348623157e308}"), 200, false,
     "{\"id\":1.7976931348623157e+308,"},
    {"a failure", HOST, CALL("\"name\":\"fail\""), 200, true, "no unit has this \"id\""},
    {"no arguments", HOST, CALL("\"name\":\"fail\",\"arguments\":null"), 200, true, "no unit has this \"id\""},

    {"none given", HOST, CALL("\"name\":\"echo\""), 200, true, "id is missing"},
    {"a required one null", HOST, ECHO("{\"id\":null}"), 200, true, "id is missing"},
    {"a string for a number", HOST, ECHO("{\"id\":\"3\"}"), 200, true, "id must be a number, not a string"},
    {"a number for a string", HOST, ECHO("{\"id\":3,\"text\":3}"), 200, true, "text must be a string, not a number"},
    {"an object for a bool", HOST, ECHO("{\"id\":3,\"flag\":{}}"), 200, true, "flag must be a boolean, not an object"},
    {"a bool for a list", HOST, ECHO("{\"id\":3,\"units\":true}"), 200, true, "units must be a list, not a boolean"},
    {"a list for a choice", HOST, ECHO("{\"id\":3,\"terrain\":[]}"), 200, true, "terrain must be a string, not a list"},
    {"a choice that is none", HOST, ECHO("{\"id\":3,\"terrain\":\"Grass\"}"), 200, true,
     "terrain is \"Grass\", which is none of \"grass\", \"deep \"water\"\""},
    {"a number no double holds", HOST, ECHO("{\"id\":1e999}"), 200, true, "id is too large a number"},
    {"a text no C string holds", HOST, ECHO("{\"id\":3,\"text\":\"a\\u0000b\"}"), 200, true,
     "text holds the character U+0000"},
    {"an unknown one", HOST, ECHO("{\"id\":3,\"Text\":\"a\"}"), 200, true,
     "there is no argument \"Text\"; there are: \"id\", \"text\", \"flag\", \"terrain\", \"units\""},
    {"one where there are none", HOST, CALL("\"name\":\"fail\",\"arguments\":{\"a\":1}"), 200, true,
     "there is no argument \"a\"; there are none"},
    {"an item that is no object", HOST, ECHO("{\"id\":3,\"units\":[{\"x\":1},2]}"), 200, true,
     "units[1] must be an object, not a number"},
    {"a missing one of an item's", HOST, ECHO("{\"id\":3,\"units\":[{\"x\":1},{}]}"), 200, true,
     "units[1].x is missing"},
    {"a wrong one of an item's item's", HOST, ECHO("{\"id\":3,\"units\":[{\"x\":1,\"tags\":[{\"tag\":1}]}]}"), 200,
     true, "units[0].tags[0].tag must be a string, not a number"},
    {"an unknown one of an item's", HOST, ECHO("{\"id\":3,\"units\":[{\"y\":1}]}"), 200, true,
     "there is no argument \"y\" in units[0]; there are: \"x\", \"tags\""},

    {"the newer era", NEWER_HEADERS "Mcp-Name: fail\r\n", CALL("\"name\":\"fail\"," META), 200, true, "no unit has"},
    {"no name in the headers", NEWER_HEADERS, CALL("\"name\":\"fail\"," META), 400, false,
     "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32020,"},
    {"another name in the headers", NEWER_HEADERS "Mcp-Name: echo\r\n", CALL("\"name\":\"fail\"," META), 400, false,
     "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32020,"},
    {"an unknown tool", HOST, CALL("\"name\":\"Echo\""), 200, false,
     "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32602,\"message\":\"Unknown tool: Echo\"}}"},
    {"no tool", HOST, CALL(""), 200, false, "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32602,"},
    {"arguments that are no object", HOST, ECHO("[]"), 200, false,
     "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32602,"},
};

TEST_WITH_TOOLS(a_call_is_answered_or_its_arguments_refused, register_echo) {
    // A game may have made the fraction's point a comma, where the system has such a locale.
    static const char *const locales[] = {"de_DE.UTF-8", "de-DE", "en_DK.UTF-8"};
    for (size_t i = 0; i < 3 && !setlocale(LC_NUMERIC, locales[i]); i++) {}
    client agent;
    CHECK(open_client(&agent, port));
    for (size_t i = 0; i < sizeof calls / sizeof *calls; i++) {
        int count = echo_count;
        int status = post(&agent, calls[i].headers, calls[i].body, strlen(calls[i].body));
        bool has_failed, has_run = echo_count > count;
        const char *result = read_result(&agent, &has_failed);
        bool is_echo = strstr(calls[i].body, "\"echo\"") && !calls[i].has_failed && *calls[i].result == '{' &&
                       strncmp(calls[i].result, "{\"jsonrpc", 9) != 0;
        if (status != calls[i].status || has_failed != calls[i].has_failed || has_run != is_echo ||
            strncmp(calls[i].result, result, strlen(calls[i].result)) != 0)
            printf("%s: %d %s%s\nin place of: %s\n", calls[i].what, status, has_run ? "run, " : "", result,
                   calls[i].result);
    }
    setlocale(LC_NUMERIC, "C"); // the next tests' printf and strtod take a point
}

// Nothing of a call is kept, whatever its bytes were and whether its agent stayed for the answer.
TEST_WITH_TOOLS(a_call_cut_off_or_broken_at_any_byte_or_left_harms_nothing, register_echo) {
    static const char message[] = ECHO(
        "{\"id\":3,\"units\":[{\"x\":1,\"tags\":[{\"tag\":\"a\\n\"}]}],\"terrain\":\"grass\"}");
    constexpr size_t size = sizeof message - 1;
    client agent;
    CHECK(open_client(&agent, port));
    CHECK_EQ_INT(200, post(&agent, HOST, message, size));
    int64_t live = test_allocations.live;
    for (size_t at = 0; at < size; at++) {
        static const char broken_bytes[] = {0, '"', '\\', '{', ']', ',', '1', 'n', (char)0xe2};
        for (size_t i = 0; i < sizeof broken_bytes; i++) {
            char body[size];
            memcpy(body, message, size);
            body[at] = broken_bytes[i];
            int status = post(&agent, HOST, body, size);
            cog_json value = open_json(agent.body);
            bool is_json = cog_json_get_type(&value) != COG_JSON_NONE;
            if ((status != 200 && status != 202 && status != 400) || (!is_json && status != 202))
                printf("byte %zu made %d: %d %s\n", at, broken_bytes[i], status, agent.body);
        }
    }
    for (int i = 0; i < 5; i++) {
        client leaving;
        CHECK(open_client(&leaving, port));
        send_post(&leaving, HOST, message, size);
        send_post(&leaving, HOST, message, size);
        close_socket(leaving.socket);
        for (int step = 0; step < 5; step++) CHECK(platform_api->test_step());
    }
    CHECK_EQ_INT(live, test_allocations.live);
}

// ---- an object of any keys, and a list of strings

static const cog_mcp_parameter value_part_parameters[] = {
    {.name = "values", .type = COG_MCP_OBJECT, .is_required = true},
    {.name = "names", .type = COG_MCP_STRINGS},
};
static const cog_mcp_parameter value_parameters[] = {
    {.name = "values", .type = COG_MCP_OBJECT, .description = "By name."},
    {.name = "names", .type = COG_MCP_STRINGS, .description = "Some names."},
    {.name = "parts", .type = COG_MCP_LIST, .parameters = value_part_parameters, .parameter_count = 2},
};

// Writes what arguments has, read by cog's reader, whose text ends where the object does.
static void write_values(cog_mcp_call call, cog_mcp_call arguments) {
    cog_bytes object = mcp_api->call_get_object(arguments, "values");
    if (!object.ptr) mcp_api->call_write_string(call, nullptr, "none");
    cog_json in = cog_json_open(object);
    cog_json_string name;
    cog_json_begin_object(&in);
    while (object.ptr && cog_json_take_field(&in, &name)) {
        char text[64];
        if (cog_json_is_equal(name, "id")) {
            snprintf(text, sizeof text, "id %llu", (unsigned long long)cog_json_read_uint64(&in));
        } else {
            cog_bytes value = cog_mcp_json_get_bytes(in);
            snprintf(text, sizeof text, "%.*s %.*s", (int)name.size, name.ptr, (int)value.size,
                     (const char *)value.ptr);
            cog_json_skip(&in);
        }
        mcp_api->call_write_string(call, nullptr, text);
    }
    if (object.ptr && !cog_json_close(&in)) printf("the object is no JSON: %s\n", in.problem);
    for (uint32_t i = 0; i < mcp_api->call_get_count(arguments, "names"); i++)
        mcp_api->call_write_string(call, nullptr, mcp_api->call_get_item_string(arguments, "names", i));
}

// Reads all of it in each of two frames.
static bool take_values(void *, void *state, cog_mcp_call call) {
    bool *has_run = state;
    mcp_api->call_begin_list(call, *has_run ? "second" : "first");
    write_values(call, call);
    for (uint32_t i = 0; i < mcp_api->call_get_count(call, "parts"); i++)
        write_values(call, mcp_api->call_get_item(call, "parts", i));
    mcp_api->call_end_list(call);
    bool has_answered = *has_run;
    *has_run = true;
    return has_answered;
}

static void register_values(void) {
    mcp_api->tool_register(&(cog_mcp_tool_desc){.name = "values",
                                                .description = "",
                                                .parameters = value_parameters,
                                                .parameter_count = 3,
                                                .call = take_values,
                                                .state_size = sizeof(bool)});
}

#define VALUES(arguments) CALL("\"name\":\"values\",\"arguments\":" arguments)

TEST_WITH_TOOLS(an_object_of_any_keys_and_a_list_of_strings_reach_the_tool_whole, register_values) {
    static const struct {
        const char *body;
        bool has_failed;
        const char *result;
    } cases[] = {
        {VALUES("{\"names\":[\"a\",\"\",\"\\u00e9\"],\"values\": {\"id\":18446744073709551615, "
              "\"a.b\":{\"x\":[1, null]},\"c\":null} ,"
              "\"parts\":[{\"values\":{},\"names\":[\"b\"]},{\"values\":{\"d\":\"}\"}}]}"),
         false,
         "{\"first\":[\"id 18446744073709551615\",\"a.b {\\\"x\\\":[1, null]}\",\"c null\",\"a\",\"\",\"\xc3\xa9\","
         "\"b\",\"d \\\"}\\\"\"],"
         "\"second\":[\"id 18446744073709551615\",\"a.b {\\\"x\\\":[1, null]}\",\"c null\",\"a\",\"\",\"\xc3\xa9\","
         "\"b\",\"d \\\"}\\\"\"],"},
        {VALUES("{\"values\":null,\"names\":[]}"), false, "{\"first\":[\"none\"],\"second\":[\"none\"],"},
        {VALUES("{\"values\":\"{}\"}"), true, "values must be an object, not a string"},
        {VALUES("{\"names\":\"a\"}"), true, "names must be a list, not a string"},
        {VALUES("{\"names\":[\"a\",null]}"), true, "names[1] must be a string, not null"},
        {VALUES("{\"parts\":[{\"values\":{},\"names\":[{}]}]}"), true,
         "parts[0].names[0] must be a string, not an object"},
        {VALUES("{\"parts\":[{}]}"), true, "parts[0].values is missing"},
    };
    client agent;
    CHECK(open_client(&agent, port));
    static const char list[] = REQUEST("1", "tools/list", "");
    CHECK_EQ_INT(200, post(&agent, HOST, list, sizeof list - 1));
    CHECK(strstr(agent.body, "\"properties\":{"
                             "\"values\":{\"type\":\"object\",\"description\":\"By name.\","
                             "\"additionalProperties\":true},"
                             "\"names\":{\"type\":\"array\",\"description\":\"Some names.\","
                             "\"items\":{\"type\":\"string\"}},"));
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        CHECK_EQ_INT(200, post(&agent, HOST, cases[i].body, strlen(cases[i].body)));
        bool has_failed;
        const char *result = read_result(&agent, &has_failed);
        if (has_failed != cases[i].has_failed || strncmp(cases[i].result, result, strlen(cases[i].result)) != 0)
            printf("%s\nin place of: %s\n", result, cases[i].result);
    }
}

// ---- the game a tool changes

static int64_t position, speed; // the game's own, which its update moves on
static uint64_t updates_run;

static void move(void *) {
    position += speed;
    updates_run++;
}

static bool set_speed(void *, void *, cog_mcp_call call) {
    speed = (int64_t)mcp_api->call_get_number(call, "speed", 0);
    mcp_api->call_write_number(call, "position", (double)position);
    mcp_api->call_write_number(call, "seen", (double)updates_run);
    mcp_api->call_write_number(call, "given", (double)mcp_api->call_get_update(call));
    return true;
}

static void register_speed(void) {
    static const cog_mcp_parameter parameters[] = {{.name = "speed", .type = COG_MCP_NUMBER, .is_required = true}};
    mcp_api->tool_register(&(cog_mcp_tool_desc){.name = "game_speed",
                                                .description = "Sets the speed.",
                                                .parameters = parameters,
                                                .parameter_count = 1,
                                                .call = set_speed});
    platform_api->on_update(move, nullptr);
}

// Two calls sent at once on one connection, and one on another: each is answered, in the order of its own connection,
// with the number of updates the tool saw, and the game goes on with what it set.
TEST_WITH_TOOLS(a_tool_runs_between_updates_and_changes_the_game, register_speed) {
    static const char go[] = CALL("\"name\":\"game_speed\",\"arguments\":{\"speed\":2}");
    static const char stop[] = CALL("\"name\":\"game_speed\",\"arguments\":{\"speed\":0}");
    client agent, other;
    CHECK(open_client(&agent, port));
    CHECK(open_client(&other, port));
    send_post(&agent, HOST "Connection: keep-alive\r\n", go, sizeof go - 1);
    send_post(&agent, HOST "Connection: close\r\n", stop, sizeof stop - 1);
    // The frames an update longer than one spans, in which no tool runs: the second call waits for the first's answer.
    for (int frame = 0; frame < 3; frame++) cog_mcp_server_run_frame();
    long long positions[2], seen[2], given[2], updates[2];
    for (int i = 0; i < 2; i++) {
        CHECK_EQ_INT(200, wait_for_answer(&agent));
        bool has_failed;
        const char *result = read_result(&agent, &has_failed);
        CHECK_EQ_INT(4, sscanf(result, "{\"position\":%lld,\"seen\":%lld,\"given\":%lld,\"update\":%lld}",
                               &positions[i], &seen[i], &given[i], &updates[i]));
        CHECK_EQ_INT(seen[i], given[i]);
        CHECK_EQ_INT(seen[i], updates[i]);
    }
    CHECK_EQ_INT(0, positions[0]);
    CHECK(updates[1] > updates[0]);
    CHECK_EQ_INT(2 * (updates[1] - updates[0]), positions[1]);
    CHECK_EQ_INT(-1, wait_for_answer(&agent)); // the last request, so the connection ends
    CHECK_EQ_INT(200, post(&other, HOST, stop, sizeof stop - 1));
}

// More agents than there are places, each with a call: those that wait for an answer keep theirs, and all are answered.
TEST_WITH_TOOLS(a_connection_that_waits_for_an_answer_keeps_its_place, register_speed) {
    static const char go[] = CALL("\"name\":\"game_speed\",\"arguments\":{\"speed\":2}");
    static client agents[20];
    constexpr size_t count = sizeof agents / sizeof *agents;
    for (size_t i = 0; i < count; i++) {
        CHECK(open_client(&agents[i], port));
        send_post(&agents[i], HOST, go, sizeof go - 1);
        cog_mcp_server_run_frame(); // as in an update longer than a frame, so no tool runs
    }
    for (size_t i = 0; i < count; i++) CHECK_EQ_INT(200, wait_for_answer(&agents[i]));
}

// ---- calls that take many frames, and calls given up

static char history[256]; // each run of the tool below, by its call's number, and each cancel, by C
static int last_answered; // it answers the calls numbered up to this one

typedef struct wait_state {
    int runs;
    char *kept; // for the call's length, as a tool may keep a picture
} wait_state;

static void write_history(char event) {
    size_t size = strlen(history);
    if (size + 1 < sizeof history) history[size] = event;
}

static bool wait_for_number(void *payload, void *state, cog_mcp_call call) {
    wait_state *wait = state;
    int number = (int)mcp_api->call_get_number(call, "number", 0);
    write_history((char)('0' + number));
    if (!wait->runs++) {
        if (wait->kept) printf("the state of call %d is not zeroed\n", number);
        wait->kept = core_api->alloc(1);
        mcp_api->call_begin_list(call, "runs"); // and goes on writing in the frames after
    }
    mcp_api->call_write_number(call, nullptr, wait->runs);
    if (number > last_answered) return false;
    if (payload != history) printf("the payload is another\n");
    core_api->free(wait->kept);
    return true;
}

static void cancel_wait(void *payload, void *state) {
    if (payload != history) printf("the payload is another\n");
    core_api->free(((wait_state *)state)->kept);
    write_history('C');
}

static bool wait_forever(void *, void *, cog_mcp_call) {
    return false;
}

static void register_wait(void) {
    mcp_api->tool_register(&(cog_mcp_tool_desc){"idle", "", .call = wait_forever});
    static const cog_mcp_parameter parameters[] = {{.name = "number", .type = COG_MCP_NUMBER, .is_required = true}};
    mcp_api->tool_register(&(cog_mcp_tool_desc){.name = "wait",
                                                .description = "Waits.",
                                                .parameters = parameters,
                                                .parameter_count = 1,
                                                .call = wait_for_number,
                                                .cancel = cancel_wait,
                                                .payload = history,
                                                .state_size = sizeof(wait_state)});
    test_allocations_api.get_time = get_time_now; // which a call is given up by
    cog_mcp_call_limit = 2;
}

static void send_wait(client *agent, int number) {
    char body[128];
    int size = snprintf(body, sizeof body, CALL("\"name\":\"wait\",\"arguments\":{\"number\":%d}"), number);
    send_post(agent, HOST, body, (size_t)size);
}

// Steps the game until the history has the event.
static void step_until(char event) {
    while (!strchr(history, event) && platform_api->test_step()) {}
}

// The runs a call's answer lists, as the text of the list.
static const char *read_runs(const client *agent) {
    static char runs[256];
    bool has_failed;
    snprintf(runs, sizeof runs, "%s", read_result(agent, &has_failed));
    char *end = strchr(runs, ']');
    if (end) end[1] = 0;
    return runs;
}

// Three calls at once, in another order than their connections': each frame runs each once, in the order they came,
// and each is answered as its tool answers, whatever the others do.
TEST_WITH_TOOLS(a_tool_that_waits_is_called_again_each_frame_until_it_answers, register_wait) {
    static const int order[] = {2, 3, 1};
    client agents[3];
    for (int i = 0; i < 3; i++) CHECK(open_client(&agents[i], port));
    for (int i = 0; i < 3; i++) {
        send_wait(&agents[order[i] - 1], order[i]);
        step_until((char)('0' + order[i]));
    }
    // One more on a connection whose call is open waits for that call's answer.
    send_wait(&agents[0], 1);
    memset(history, 0, sizeof history);
    // An update longer than a frame, in whose frames no tool runs, and a suspend, which gives no call up. After it
    // Windows may not give the port back while its connections are open, an error of no matter here.
    core_api->set_log_level(COG_LOG_FATAL);
    cog_mcp_server_run_frame();
    cog_plugin_run_phase(COG_PLUGIN_SUSPEND, 0);
    for (int step = 0; step < 2; step++) CHECK(platform_api->test_step());
    CHECK_EQ_STR("231231", history);

    last_answered = 1;
    CHECK_EQ_INT(200, wait_for_answer(&agents[0]));
    CHECK_EQ_STR("{\"runs\":[1,2,3,4]", read_runs(&agents[0]));
    CHECK_EQ_INT(200, wait_for_answer(&agents[0]));
    CHECK_EQ_STR("{\"runs\":[1]", read_runs(&agents[0]));
    CHECK(!strchr(history, 'C'));
    last_answered = 3;
    CHECK_EQ_INT(200, wait_for_answer(&agents[1]));
    CHECK_EQ_INT(200, wait_for_answer(&agents[2]));
    CHECK(!strchr(history, 'C')); // an answered call is never cancelled
}

static void hang_up(client *agent) {
    close_socket(agent->socket);
}

// An agent that sends no more counts as having hung up, though it might still read.
static void end_sending(client *agent) {
    shutdown(agent->socket, 1); // SHUT_WR, and Windows' SD_SEND
}

static void send_more_and_hang_up(client *agent) {
    send_wait(agent, 2);
    close_socket(agent->socket);
}

static void quit_game(client *) {
    cog_plugin_run_phase(COG_PLUGIN_SHUTDOWN, 0);
}

TEST_WITH_TOOLS(a_call_given_up_is_cancelled_once_and_leaves_nothing_behind, register_wait) {
    static const struct {
        const char *what;
        void (*give_up)(client *agent);
    } ways[] = {{"hung up", hang_up},
                {"sends no more", end_sending},
                {"hung up after another request", send_more_and_hang_up},
                {"the game quits", quit_game}}; // the last, since it stops listening
    int64_t live = test_allocations.live;
    client agent;
    CHECK(open_client(&agent, port));

    // By time: the agent reads why, and calls again on the same connection.
    send_wait(&agent, 1);
    step_until('1');
    now += 1.5;
    CHECK(platform_api->test_step());
    CHECK(!strchr(history, 'C'));
    now += 0.5;
    CHECK_EQ_INT(200, wait_for_answer(&agent));
    bool has_failed;
    CHECK_EQ_STR("wait was given up: it has not answered in 2 seconds", read_result(&agent, &has_failed));
    CHECK(has_failed);

    // A tool with no cancel, and no time at all.
    static const char idle[] = CALL("\"name\":\"idle\"");
    cog_mcp_call_limit = 0;
    CHECK_EQ_INT(200, post(&agent, HOST, idle, sizeof idle - 1));
    CHECK_EQ_STR("idle was given up: it has not answered in 0 seconds", read_result(&agent, &has_failed));
    cog_mcp_call_limit = 2;

    // A script that sends no more still gets an answer that takes one frame.
    last_answered = 1;
    client script;
    CHECK(open_client(&script, port));
    send_wait(&script, 1);
    end_sending(&script);
    CHECK_EQ_INT(200, wait_for_answer(&script));
    close_socket(script.socket);

    for (size_t i = 0; i < sizeof ways / sizeof *ways; i++) {
        last_answered = 1;
        send_wait(&agent, 1);
        CHECK_EQ_INT(200, wait_for_answer(&agent));
        CHECK_EQ_STR("{\"runs\":[1]", read_runs(&agent));
        last_answered = 0;
        memset(history, 0, sizeof history);
        client leaving;
        CHECK(open_client(&leaving, port));
        send_wait(&leaving, 1);
        step_until('1');
        ways[i].give_up(&leaving);
        step_until('C');
        size_t size = strlen(history);
        if (strchr(history, 'C') != history + size - 1 || strchr(history, '2'))
            printf("%s: %s\n", ways[i].what, history);
    }
    CHECK_EQ_INT(live, test_allocations.live); // the server has closed every connection
}

// ---- what a tool's author gets wrong

#define CHECK_REFUSED(text, ...)                                                                                       \
    do {                                                                                                               \
        __VA_ARGS__;                                                                                                   \
        CHECK_EQ_STR(text, core_api->get_last_error());                                                                \
    } while (0)

static cog_mcp_call kept_call;

static void misuse_call(cog_mcp_call call) {
    kept_call = call;
    CHECK_REFUSED("mcp_api->call_get_number: bad has no number named Id", mcp_api->call_get_number(call, "Id", 0));
    CHECK_REFUSED("mcp_api->call_get_string: bad has no string named units",
                  mcp_api->call_get_string(call, "units", ""));
    CHECK_REFUSED("mcp_api->call_has_argument: bad has no parameter named NULL",
                  mcp_api->call_has_argument(call, nullptr));
    CHECK_REFUSED("mcp_api->call_get_object: bad has no object named units", mcp_api->call_get_object(call, "units"));
    CHECK_REFUSED("mcp_api->call_get_item_string: names has 1 strings, and none at 1",
                  mcp_api->call_get_item_string(call, "names", 1));
    cog_mcp_call none = {.id = 1};
    CHECK_REFUSED("mcp_api->call_get_item: units has 1 items, and none at 1",
                  none = mcp_api->call_get_item(call, "units", 1));
    CHECK_REFUSED("mcp_api->call_get_number: the call has ended, or is none", mcp_api->call_get_number(none, "x", 0));

    CHECK_REFUSED("mcp_api->call_write_number: name is NULL outside a list",
                  mcp_api->call_write_number(call, nullptr, 1));
    CHECK_REFUSED("mcp_api->call_end_object: the innermost that the tool began is no object",
                  mcp_api->call_end_object(call));
    mcp_api->call_begin_list(call, "list");
    CHECK_REFUSED("mcp_api->call_write_bool: \"a\" is written into a list, whose items have no names",
                  mcp_api->call_write_bool(call, "a", true));
    CHECK_REFUSED("mcp_api->call_end_object: the innermost that the tool began is no object",
                  mcp_api->call_end_object(call));
    mcp_api->call_write_number(call, nullptr, (double)NAN);
    mcp_api->call_write_string(call, nullptr, nullptr);
    mcp_api->call_write_json(call, nullptr, " {\"a\":[1, 2]} ");
    mcp_api->call_end_list(call);

    // JSON of a library's: a field, and an object whose fields join the answer's.
    mcp_api->call_write_json(call, "piece", "[true]");
    mcp_api->call_write_json(call, nullptr, " { } ");
    mcp_api->call_write_json(call, nullptr, "{ \"b\" : 1, \"c\" : \"}\" }");
    CHECK_REFUSED("mcp_api->call_write_json: name is NULL outside a list",
                  mcp_api->call_write_json(call, nullptr, "[1]"));
    CHECK_REFUSED("mcp_api->call_write_json: the text is not JSON: line 1: expected , or }",
                  mcp_api->call_write_json(call, "broken", "{\"a\":1"));
    static const uint8_t png[] = "\x89PNG\r\n\x1a\n"; // as much of one as is checked
    CHECK_REFUSED("mcp_api->call_write_picture: the bytes are no PNG",
                  mcp_api->call_write_picture(call, (cog_bytes){png, 7}));
    mcp_api->call_write_picture(call, (cog_bytes){png, 8});
    CHECK_REFUSED("mcp_api->call_write_picture: the answer has a picture already",
                  mcp_api->call_write_picture(call, (cog_bytes){png, 8}));
    CHECK_REFUSED("mcp_api->call_write_json: json is NULL", mcp_api->call_write_json(call, "none", nullptr));

    // More than an answer may nest, all left open.
    for (int i = 1; i < 64; i++) mcp_api->call_begin_object(call, "o");
    CHECK_REFUSED("mcp_api->call_begin_list: 64 objects and lists are open already",
                  mcp_api->call_begin_list(call, "l"));
}

static bool write_badly(void *, void *, cog_mcp_call call) {
    misuse_call(call);
    return true;
}

static void register_badly(void) {
    core_api->set_log_level(COG_LOG_FATAL); // the errors are checked as they are made
    static const cog_mcp_parameter parameters[] = {
        {.name = "units", .type = COG_MCP_LIST, .parameters = item_parameters, .parameter_count = 2},
        {.name = "names", .type = COG_MCP_STRINGS},
    };
    static const char *const choices[] = {"b", nullptr};
    static const cog_mcp_parameter endless[] = {
        {.name = "children", .type = COG_MCP_LIST, .parameters = endless, .parameter_count = 1}};
    static const cog_mcp_parameter wrong[][2] = {
        {{.name = nullptr}},
        {{.name = "a_name_of_more_than_the_sixty_three_bytes_that_the_name_may_have_"}},
        {{.name = "a"}, {.name = "a", .type = COG_MCP_BOOL}},
        {{.name = "a", .type = (cog_mcp_type)7}},
        {{.name = "a", .type = COG_MCP_CHOICE}},
        {{.name = "a", .type = COG_MCP_CHOICE, .choices = choices, .choice_count = 2}},
        {{.name = "a", .type = COG_MCP_LIST, .parameter_count = 1}},
    };
    const struct {
        cog_mcp_tool_desc desc;
        const char *error;
    } descs[] = {
        {{.name = nullptr}, "the name \"\" is not 1 to 128 of A-Z, a-z, 0-9, _, - and ."},
        {{.name = "a b"}, "the name \"a b\" is not 1 to 128 of A-Z, a-z, 0-9, _, - and ."},
        {{.name = "t", .call = write_badly}, "t: description is NULL"},
        {{.name = "t", .description = ""}, "t: call is NULL"},
        {{"t", "", nullptr, 1, write_badly}, "t: parameters is NULL with a count of 1"},
        {{"t", "", wrong[0], 1, write_badly}, "t: parameter 0's name is not 1 to 63 bytes"},
        {{"t", "", wrong[1], 1, write_badly}, "t: parameter 0's name is not 1 to 63 bytes"},
        {{"t", "", wrong[2], 2, write_badly}, "t: two parameters are named a"},
        {{"t", "", wrong[3], 1, write_badly}, "t: a's type is 7, none of cog_mcp_type's"},
        {{"t", "", wrong[4], 1, write_badly}, "t: a has no choices, or a NULL one"},
        {{"t", "", wrong[5], 1, write_badly}, "t: a has no choices, or a NULL one"},
        {{"t", "", wrong[6], 1, write_badly}, "t: parameters is NULL with a count of 1"},
        {{"t", "", endless, 1, write_badly}, "t: more than 8 lists are inside one another"},
    };
    for (size_t i = 0; i < sizeof descs / sizeof *descs; i++) {
        mcp_api->tool_register(&descs[i].desc);
        char expected[256];
        snprintf(expected, sizeof expected, "mcp_api->tool_register: %s", descs[i].error);
        CHECK_EQ_STR(expected, core_api->get_last_error());
    }
    CHECK_REFUSED("mcp_api->tool_register: desc is NULL", mcp_api->tool_register(nullptr));
    mcp_api->tool_register(&(cog_mcp_tool_desc){"bad", "", parameters, 2, write_badly});
}

TEST_WITH_TOOLS(a_tool_that_is_wrong_is_refused_and_one_that_writes_wrongly_still_answers_in_json, register_badly) {
    CHECK_REFUSED(
        "mcp_api->tool_register: t: the loop runs, and an agent has read the tools: register it before cog_run",
        mcp_api->tool_register(&(cog_mcp_tool_desc){"t", "", .call = write_badly}));
    static const char bad[] = CALL("\"name\":\"bad\",\"arguments\":{\"units\":[{\"x\":1}],\"names\":[\"a\"]}");
    client agent;
    CHECK(open_client(&agent, port));
    CHECK_EQ_INT(200, post(&agent, HOST, bad, sizeof bad - 1));
    bool has_failed;
    static const char expected[] =
        "{\"list\":[null,null,{\"a\":[1, 2]}],\"piece\":[true], \"b\" : 1, \"c\" : \"}\" ,\"o\":{";
    const char *result = read_result(&agent, &has_failed);
    CHECK_EQ_INT(0, strncmp(expected, result, sizeof expected - 1));
    cog_json update = cog_mcp_json_find_field(open_json(result), "update");
    CHECK(cog_json_get_type(&update) == COG_JSON_NUMBER && !has_failed);
    CHECK_REFUSED("mcp_api->call_write_bool: the call has ended, or is none",
                  mcp_api->call_write_bool(kept_call, "a", true));
}

#endif
