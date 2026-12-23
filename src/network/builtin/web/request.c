// The web's requests (network.h), which cog.js's request.js sends with fetch, on the page's own thread, and answers
// through the exports below as the browser gives control back to it, so no call blocks.

#include "network/builtin/network.h"

// cog.js's: sends request, each text and the body copied at the call, its headers header_count at headers. timeout is
// in seconds, and has_linger whether it is to outlive the page, where the browser allows that. Ends it through one of
// the exports, never before this returns.
[[clang::import_module("cog"), clang::import_name("network_request_send")]] void
cog_web_network_request_send(cog_network_request *request, const char *url, const char *method,
                             const cog_request_header *headers, uint32_t header_count, const void *body,
                             size_t body_size, double timeout, bool has_linger);

// cog.js's: stops request, of which it says nothing more; false where it is ending it already.
[[clang::import_module("cog"), clang::import_name("network_request_cancel")]] bool
cog_web_network_request_cancel(cog_network_request *request);

// ---- cog.js's answers

// Memory for what cog.js hands over: a piece of an answer, or why a request failed.
[[clang::export_name("cog_web_network_alloc")]] void *cog_web_network_alloc(size_t size) {
    return core_api->alloc(size);
}

// The next size bytes of an answer's body, from cog_web_network_alloc; false once cog.js is to take no more of it, and
// to finish the request.
[[clang::export_name("cog_web_network_request_add_answer")]] bool
cog_web_network_request_add_answer(cog_network_request *request, void *bytes, size_t size) {
    bool is_taken = cog_network_request_add_answer(request, bytes, size);
    core_api->free(bytes);
    return is_taken;
}

[[clang::export_name("cog_web_network_request_finish")]] void
cog_web_network_request_finish(cog_network_request *request, int status) {
    cog_network_request_finish(request, status);
}

// The reason is length bytes of UTF-8, from cog_web_network_alloc.
[[clang::export_name("cog_web_network_request_fail")]] void
cog_web_network_request_fail(cog_network_request *request, char *reason, size_t length) {
    cog_network_request_fail(request, "%.*s", (int)length, reason);
    core_api->free(reason);
}

// ---- the hooks

void cog_network_builtin_send_request(cog_network_request *request) {
    const cog_request_desc *desc = &request->desc;
    cog_web_network_request_send(request, desc->url, desc->method, desc->headers, desc->header_count, desc->body.ptr,
                                 desc->body.size, desc->timeout, desc->linger > 0);
}

void cog_network_builtin_cancel_request(cog_network_request *request) {
    // The game may close a request from its log's callback, as the reason that request failed is logged.
    if (cog_web_network_request_cancel(request)) cog_network_request_fail(request, "closed");
}
