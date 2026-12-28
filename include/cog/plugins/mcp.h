// cog/plugins/mcp.h: MCP's api: the tools a running game offers an agent, a person's AI assistant or a script, that
// attaches to it. Transcribed from docs/api.md, mcp; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_MCP_H
#define COG_PUBLIC_MCP_H

#include "../core.h"

#ifdef __cplusplus
extern "C" {
#endif

// A call an agent made of a tool, or one item of a list among its arguments, which is read the same way. The same
// in each frame the tool is called, and good until it has answered or the call was given up.
typedef struct cog_mcp_call { uint32_t id, arguments; } cog_mcp_call;

typedef enum cog_mcp_type {
    COG_MCP_NUMBER, COG_MCP_STRING, COG_MCP_BOOL, COG_MCP_CHOICE,
    COG_MCP_LIST,      // a list of objects, with a table of parameters of their own
    COG_MCP_OBJECT,    // a JSON object of any keys, what is in it the tool's to check
    COG_MCP_STRINGS    // a list of strings
} cog_mcp_type;

typedef struct cog_mcp_parameter {   // a table of them, and what it points at, outlives the tool
    const char                     *name;              // 1 to 63 bytes, each parameter's of a table its own
    cog_mcp_type                    type;
    const char                     *description;       // for the agent; may be NULL
    bool                            is_required;
    const char *const              *choices;           // COG_MCP_CHOICE's names
    uint32_t                        choice_count;
    const struct cog_mcp_parameter *parameters;        // COG_MCP_LIST's, those of each of its objects; 8 such lists deep at most
    uint32_t                        parameter_count;
} cog_mcp_parameter;

typedef struct cog_mcp_tool_desc {   // copied at the call, its name and description too, but not its parameters
    const char              *name;            // its plugin's first, such as "ui_elements": 1 to 128 of A-Z, a-z, 0-9, _, - and .
    const char              *description;     // what an agent reads to choose it
    const cog_mcp_parameter *parameters;
    uint32_t                 parameter_count;
    bool (*call)(void *payload, void *state, cog_mcp_call call);   // true: answered; false: again next frame
    void (*cancel)(void *payload, void *state);                    // once, where the call is given up; may be NULL
    void                    *payload;
    size_t                   state_size;      // bytes kept for each call, zeroed as it begins; 0 = none, state NULL
    bool                     is_read_only;    // changes nothing, so an agent may repeat it
} cog_mcp_tool_desc;

typedef struct cog_mcp_api {
    // Offers a tool to agents, or replaces the one of that name. Called before cog_run; later, or with a desc that is
    // wrong, it does nothing and sets the last error.
    void (*tool_register)(const cog_mcp_tool_desc *desc);

    // Arguments, by name; the default where the agent gave none. A name or a type the tool's table lacks sets the last
    // error, and reads as one not given.
    bool (*call_has_argument)(cog_mcp_call call, const char *name);
    double (*call_get_number)(cog_mcp_call call, const char *name, double default_value);
    const char *(*call_get_string)(cog_mcp_call call, const char *name, const char *default_value);   // valid until the call ends
    bool (*call_get_bool)(cog_mcp_call call, const char *name, bool default_value);
    uint32_t (*call_get_choice)(cog_mcp_call call, const char *name, uint32_t default_index);   // its place in choices
    uint32_t (*call_get_count)(cog_mcp_call call, const char *name);                            // a list's items, or its strings
    cog_mcp_call (*call_get_item)(cog_mcp_call call, const char *name, uint32_t index);

    // The answer, an object already open. name is NULL inside a list, and nowhere else; what does not fit where it is
    // written is left out and sets the last error.
    void (*call_write_number)(cog_mcp_call call, const char *name, double value);        // null for NaN and the infinities
    void (*call_write_string)(cog_mcp_call call, const char *name, const char *value);   // null for NULL
    void (*call_write_bool)(cog_mcp_call call, const char *name, bool value);
    void (*call_begin_object)(cog_mcp_call call, const char *name);
    void (*call_end_object)(cog_mcp_call call);
    void (*call_begin_list)(cog_mcp_call call, const char *name);
    void (*call_end_list)(cog_mcp_call call);
    void (*call_write_json)(cog_mcp_call call, const char *name, const char *json);   // name NULL in an object: an object whose fields join its own
    void (*call_write_picture)(cog_mcp_call call, cog_bytes png);                     // copied; beside the object, wherever it is called, and one at most
    bool (*call_fail)(cog_mcp_call call, const char *text);                           // the tool's error, in the answer's place; returns true, to return at once

    uint64_t (*call_get_update)(cog_mcp_call call);   // how many updates have run
    void (*call_keep_update)(cog_mcp_call call);      // the answer's "update" is the number now, not at its end; the last call counts

    // Arguments again. An object's JSON as the agent wrote it, for cog_json_open; {0} where the agent gave none. Valid
    // until the call ends.
    cog_bytes (*call_get_object)(cog_mcp_call call, const char *name);
    // One string of a COG_MCP_STRINGS, of the call_get_count there are; NULL past the last, setting the last error.
    // Valid until the call ends.
    const char *(*call_get_item_string)(cog_mcp_call call, const char *name, uint32_t index);
} cog_mcp_api;

#define COG_MCP_API         "cog.mcp"
#define COG_MCP_API_VERSION COG_VERSION_NUM(1, 1, 0)

static inline const cog_mcp_api *cog_mcp_api_get(void);   // the registered MCP at this header's version, or NULL

// Registers MCP's plugin, under COG_MCP_API, which cog_plugin_register_builtins does not: a game calls it after its
// composition, in the builds it wants agents in, and its tools after it. From the first frame it listens on 127.0.0.1
// alone; on the web it logs one line and no tool is ever called.
// port: 0 = 7654. name: which game answers. instructions: what the game is, for an agent; may be NULL. Both are
// copied; a NULL or empty name does nothing and sets the last error. Requires core, registered before it.
COG_API void cog_mcp_builtin_register(uint16_t port, const char *name, const char *instructions);

static inline const cog_mcp_api *cog_mcp_api_get(void) {
    return (const cog_mcp_api *)cog_api_get(COG_MCP_API, COG_MCP_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_MCP_H
