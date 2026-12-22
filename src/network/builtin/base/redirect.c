// Where a redirect leads (base.h), for a client that follows them itself, its system's not doing it as the others do.

#include "network/builtin/base/base.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

// As many redirects as a browser follows: https://fetch.spec.whatwg.org/#http-redirect-fetch.
constexpr int max_redirects = 20;

// Whether text starts with a scheme, as an absolute url does: https://www.rfc-editor.org/rfc/rfc3986#section-3.1.
static bool has_scheme(const char *text) {
    size_t length = strspn(text, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-.");
    return length > 0 && text[length] == ':' && !strchr("0123456789+-.", text[0]);
}

// Takes "." and ".." out of path, a url's from its first '/', its query left as it is.
static void remove_dot_segments(char *path) {
    char *to = path;
    const char *from = path;
    while (*from == '/') {
        size_t length = strcspn(from + 1, "/?");
        bool is_last = from[1 + length] != '/';
        bool is_same = length == 1 && from[1] == '.', is_parent = length == 2 && strncmp(from + 1, "..", 2) == 0;
        if (is_parent)
            while (to > path && *--to != '/') {}
        if (!is_same && !is_parent) {
            memmove(to, from, length + 1);
            to += length + 1;
        } else if (is_last) {
            *to++ = '/';
        }
        from += length + 1;
    }
    memmove(to, from, strlen(from) + 1);
}

char *cog_network_resolve_url(const char *url, const char *location) {
    size_t scheme_end = strcspn(url, ":") + 1;
    size_t host_end = scheme_end + 2 + strcspn(url + scheme_end + 2, "/?#");
    size_t path_end = host_end + strcspn(url + host_end, "?#");
    size_t kept = path_end; // how much of url comes before location
    if (has_scheme(location)) kept = 0;
    else if (strncmp(location, "//", 2) == 0) kept = scheme_end;
    else if (location[0] == '/') kept = host_end;
    else if (location[0] == 0 || location[0] == '#') kept = strcspn(url, "#");
    else if (location[0] != '?')
        while (kept > host_end && url[kept - 1] != '/') kept--;

    // Each character of location may become three, after a '/' that url's host may lack.
    char *resolved = core_api->alloc(kept + 1 + strlen(location) * 3 + 1);
    memcpy(resolved, url, kept);
    char *at = resolved + kept;
    if (kept == host_end && location[0] && !strchr("/?#", location[0])) *at++ = '/';
    for (const char *c = location; *c && *c != '#'; c++) {
        if (*c > ' ' && *c <= '~' && !strchr("\"<>\\^`{|}", *c)) *at++ = *c;
        else at += snprintf(at, 4, "%%%02X", (unsigned char)*c);
    }
    *at = 0;

    char *host = strstr(resolved, "://");
    if (host) remove_dot_segments(host + 3 + strcspn(host + 3, "/?"));
    return resolved;
}

bool cog_network_has_same_server(const char *url, const char *other) {
    size_t length = strcspn(url, ":") + 3;
    length += strcspn(url + length, "/?#");
    for (size_t i = 0; i < length; i++)
        if (tolower((unsigned char)url[i]) != tolower((unsigned char)other[i])) return false;
    return other[length] == 0 || strchr("/?#", other[length]);
}

// Whether text starts with prefix, a lower-case one, in any case.
static bool has_prefix(const char *text, const char *prefix) {
    while (*prefix && tolower((unsigned char)*text) == *prefix) text++, prefix++;
    return !*prefix;
}

bool cog_network_is_secure(const char *url) {
    return has_prefix(url, "https://");
}

cog_network_route cog_network_make_route(const cog_request_desc *desc) {
    size_t size = strlen(desc->url) + 1;
    return (cog_network_route){.url = memcpy(core_api->alloc(size), desc->url, size), .method = desc->method};
}

bool cog_network_is_redirect(int status) {
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

// Whether a redirect with status is asked for with a GET, and no body, in the place of method, as a browser does.
static bool is_method_lost(const char *method, int status) {
    if (status == 303) return strcmp(method, "GET") != 0 && strcmp(method, "HEAD") != 0;
    return strcmp(method, "POST") == 0 && (status == 301 || status == 302);
}

const char *cog_network_follow_redirect(cog_network_route *route, int status, const char *location) {
    if (route->redirect_count++ == max_redirects) return "it was redirected more than 20 times";
    char *url = cog_network_resolve_url(route->url, location);
    const char *why_not = nullptr;
    if (!cog_network_is_secure(url) && !has_prefix(url, "http://"))
        why_not = "it was redirected to what is neither https:// nor http://";
    else if (cog_network_is_secure(route->url) && !cog_network_is_secure(url))
        why_not = "it was redirected from https:// to http://";
    if (why_not) {
        core_api->free(url);
        return why_not;
    }
    if (is_method_lost(route->method, status)) {
        route->method = "GET";
        route->has_lost_body = true;
    }
    if (!cog_network_has_same_server(route->url, url)) route->has_left_server = true;
    core_api->free(route->url);
    route->url = url;
    return nullptr;
}

bool cog_network_takes_header(const cog_network_route *route, const char *name) {
    bool is_authorization = has_prefix(name, "authorization") && !name[strlen("authorization")];
    if (route->has_left_server && is_authorization) return false;
    return !route->has_lost_body || !has_prefix(name, "content-");
}
