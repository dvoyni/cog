// mcp's private header: a small HTTP server on 127.0.0.1, served from the plugin's frame over sockets that never block,
// and the tools it calls between updates (architecture.md, MCP).

#ifndef COG_MCP_H
#define COG_MCP_H

#include "cog.h"
#include "core/api.h"

// ---- What the game gave as it registered MCP (api.c)

typedef struct cog_mcp_registration {
    uint16_t port;
    char *name;          // NULL until MCP is registered
    char *instructions;  // cog's own, then the game's
} cog_mcp_registration;

extern cog_mcp_registration cog_mcp_registered;

// Characters that nothing terminates; ptr is NULL for none.
typedef struct cog_mcp_text {
    const char *ptr;
    size_t size;
} cog_mcp_text;

// ---- The server (server.c)

// Listens where it does not yet, takes the agents that came, and moves every connection on by what is there. It waits
// for nothing, and allocates nothing while no agent calls.
void cog_mcp_server_run_frame(void);

// Sends the answers of the calls that have one, and gives up those whose agent has hung up. Called with no update
// running, since a tool's cancel may change what an update does.
void cog_mcp_server_end_calls(void);

// Stops listening until the next frame, leaving the connections open.
void cog_mcp_server_stop_listening(void);

// Stops listening and closes every connection, giving up its call, so with no update running either.
void cog_mcp_server_close(void);

// ---- A request's head (http.c)

// The most bytes of a request's head, and of its body.
constexpr size_t cog_mcp_most_head = 16 * 1024;
constexpr size_t cog_mcp_most_body = 1024 * 1024;

typedef struct cog_mcp_request {
    int refusal;             // the status to refuse it with, as soon as its head tells; 0 for none
    bool is_whole;           // all of it is there: a POST to answer
    bool ends_connection;    // its answer is the connection's last
    bool awaits_continue;    // the agent sends the body once it is told to
    cog_mcp_text protocol_version, method, name; // the MCP-Protocol-Version, Mcp-Method and Mcp-Name headers
    cog_mcp_text body;       // once whole
    size_t size;             // once whole, the bytes it took
} cog_mcp_request;

// Reads the request the size bytes at bytes begin with, as far as it has come.
cog_mcp_request cog_mcp_request_read(const char *bytes, size_t size);

// ---- A message's JSON (json.c)

// A value is a reading with it due, and none is one with nothing due, whose type is COG_JSON_NONE.

// Gives the value text is, checked to be JSON to its end; false where it is not, with none given and its problem saying
// why. The calls below read what was checked so.
bool cog_mcp_json_open(cog_bytes text, cog_json *value);

// An object's field of that name, the first of several, or none where it has none or is no object.
cog_json cog_mcp_json_find_field(cog_json object, const char *name);

// A value as it stands in the message, with no spaces around it; no bytes for none.
cog_bytes cog_mcp_json_get_bytes(cog_json value);

// Copies a string, terminated, its escapes read, which never takes more than its value's bytes; false, with "" copied,
// where the value is no string, does not fit in size bytes, or holds a NUL or half a surrogate pair.
bool cog_mcp_json_copy_string(cog_json value, char *copy, size_t size);

// ---- The tools (tool.c)

// The most lists that may be inside one another in a tool's parameters.
constexpr int cog_mcp_most_list_depth = 8;

// The most characters of a tool's name, the protocol's, and of a parameter's, by which a field is found.
constexpr size_t cog_mcp_most_tool_name = 128;
constexpr size_t cog_mcp_most_parameter_name = 63;

// A copy from core_api->alloc.
char *cog_mcp_copy_text(const char *text);

void cog_mcp_tool_register(const cog_mcp_tool_desc *desc);

// Has every tool registered from here on refused, since the loop runs.
void cog_mcp_end_registering(void);

// The tool of that name, or NULL. It stays where it is once the loop runs.
const cog_mcp_tool_desc *cog_mcp_find_tool(const char *name);

// Writes each tool as tools/list gives it, in the order they were registered, into an open list.
void cog_mcp_write_tools(cog_json_writer *answer);

// ---- A call's arguments (arguments.c)

typedef struct cog_mcp_argument {
    bool is_given;
    union {
        double number;
        const char *text;
        bool flag;
        uint32_t choice;
        cog_bytes object; // its JSON
        struct {
            uint32_t first, count; // its objects, or, of a list of strings, arguments that are each a text
        } list;
    };
} cog_mcp_argument;

// The arguments themselves, or an item of a list among them: an argument for each parameter, in their order.
typedef struct cog_mcp_argument_object {
    const cog_mcp_parameter *parameters;
    uint32_t parameter_count, first_argument;
} cog_mcp_argument_object;

typedef struct cog_mcp_arguments {
    cog_mcp_argument_object *objects; // the first the arguments themselves, a list's items one after another
    cog_mcp_argument *arguments;
    size_t object_count, object_capacity, argument_count, argument_capacity;
    char *texts; // the strings, each terminated, and the objects' JSON
} cog_mcp_arguments;

// Reads object, an object or none, by the tool's parameters; false, with what is wrong written for the agent, where one
// is missing, wrong or unknown. Either way cog_mcp_arguments_free frees them.
bool cog_mcp_arguments_read(cog_mcp_arguments *arguments, const cog_mcp_tool_desc *tool, cog_json object,
                            char *problem, size_t problem_size);
void cog_mcp_arguments_free(cog_mcp_arguments *arguments);

// ---- An answer's picture (picture.c)

typedef struct cog_mcp_picture {
    uint8_t *png; // NULL for no picture
    size_t png_size;
    char *base64; // a string of JSON, once the job is done
    size_t base64_size;
    cog_job job;
} cog_mcp_picture;

// Copies a PNG and has a job encode it. The picture stays where it is until it is freed.
void cog_mcp_picture_start(cog_mcp_picture *picture, cog_bytes png);

// Whether it is encoded, or there is none.
bool cog_mcp_picture_is_ready(const cog_mcp_picture *picture);
void cog_mcp_picture_free(cog_mcp_picture *picture);

// ---- Calls (call.c)

// The seconds of the machine's clock a call may stay open, since a paused game's own time stands still. Set by a test.
extern double cog_mcp_call_limit;

// A tool an agent called, from its request until its answer is sent or its connection is gone.
typedef struct cog_mcp_open_call {
    struct cog_mcp_open_call *next; // the one that came after it
    uint32_t id;                    // cog_mcp_call's
    const cog_mcp_tool_desc *tool;
    cog_mcp_arguments arguments;
    char *request_id;               // JSON, the protocol's
    size_t request_id_size;
    bool is_newer;                  // the era the answer is written in
    void *state;                    // the tool's, NULL where it keeps none
    double opened_at;               // by core_api->get_time
    bool has_ended;                 // the tool has answered, or was given up: it is not called again
    char *failure;                  // the text the tool failed with, NULL for none
    cog_json_writer answer;         // whose outermost object is open until the tool has ended
    cog_mcp_picture picture;
    bool is_update_kept;            // the tool said which moment its answer describes
    uint64_t kept_update;           // how many updates had run at it
} cog_mcp_open_call;

// Registers the api under COG_MCP_API.
void cog_mcp_register_api(void);

// Opens a call, which takes the arguments and copies the request's id.
cog_mcp_open_call *cog_mcp_call_open(const cog_mcp_tool_desc *tool, const cog_mcp_arguments *arguments,
                                     cog_bytes request_id, bool is_newer);

// Frees a call, and has its tool cancel it first where it has not ended.
void cog_mcp_call_close(cog_mcp_open_call *call);

// Whether the answer of a call may be sent: it has ended, and its picture is encoded.
bool cog_mcp_call_has_answer(const cog_mcp_open_call *call);

// Runs the tool of each open call once, in the order they came, and gives up those open too long.
void cog_mcp_calls_run(uint64_t updates);

// ---- The protocol (protocol.c)

// Answers a POST's message, writing the answer's body where it has one, and returns its HTTP status; or opens the call
// it makes of a tool, in *call, whose answer cog_mcp_protocol_answer_call writes once cog_mcp_call_has_answer says so.
int cog_mcp_protocol_answer(const cog_mcp_request *request, cog_json_writer *answer, cog_mcp_open_call **call);
int cog_mcp_protocol_answer_call(const cog_mcp_open_call *call, cog_json_writer *answer);

// ---- The system's sockets, in its own directory: none blocks, raises a signal or passes to a child process

typedef intptr_t cog_mcp_socket;
constexpr cog_mcp_socket cog_mcp_no_socket = -1;

// Listens on 127.0.0.1's port; cog_mcp_no_socket, with why written, where it cannot.
cog_mcp_socket cog_mcp_socket_listen(uint16_t port, char *why, size_t why_size);

// The next connection that came, or cog_mcp_no_socket.
cog_mcp_socket cog_mcp_socket_accept(cog_mcp_socket listener);

// The bytes received or sent, 0 where there is nothing now or no room, and -1 once the other side is gone.
ptrdiff_t cog_mcp_socket_receive(cog_mcp_socket socket, char *bytes, size_t size);
ptrdiff_t cog_mcp_socket_send(cog_mcp_socket socket, const char *bytes, size_t size);

// Tells the other side that nothing more comes; it may still be sending.
void cog_mcp_socket_end_sending(cog_mcp_socket socket);
void cog_mcp_socket_close(cog_mcp_socket socket);

#endif // COG_MCP_H
