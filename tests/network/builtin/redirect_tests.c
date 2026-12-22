// Where a redirect leads, as base works it out for a client that follows them itself (network/builtin/base/base.h).

#include "cog.h"
#include "network/builtin/base/base.h"
#include "test.h"

static void check_leads(const char *expected, const char *url, const char *location) {
    char *resolved = cog_network_resolve_url(url, location);
    CHECK_EQ_STR(expected, resolved);
    core_api->free(resolved);
}

// RFC 3986's own examples, 5.4, but for the fragment, which no server is sent.
TEST(a_location_resolves_as_the_standard_has_it) {
    static const char *const examples[][2] = {
        {"g", "http://a/b/c/g"},          {"./g", "http://a/b/c/g"},        {"g/", "http://a/b/c/g/"},
        {"/g", "http://a/g"},             {"//g", "http://g"},              {"?y", "http://a/b/c/d;p?y"},
        {"g?y", "http://a/b/c/g?y"},      {"#s", "http://a/b/c/d;p?q"},     {"g#s", "http://a/b/c/g"},
        {";x", "http://a/b/c/;x"},        {"", "http://a/b/c/d;p?q"},       {".", "http://a/b/c/"},
        {"./", "http://a/b/c/"},          {"..", "http://a/b/"},            {"../", "http://a/b/"},
        {"../g", "http://a/b/g"},         {"../..", "http://a/"},           {"../../g", "http://a/g"},
        {"../../../g", "http://a/g"},     {"/./g", "http://a/g"},           {"/../g", "http://a/g"},
        {"g.", "http://a/b/c/g."},        {"..g", "http://a/b/c/..g"},      {"./g/.", "http://a/b/c/g/"},
        {"g/../h", "http://a/b/c/h"},     {"g?y/../x", "http://a/b/c/g?y/../x"},
        {"https://g/x", "https://g/x"},   {"mailto:g", "mailto:g"},
        {"https:g", "https:g"},
    };
    for (size_t i = 0; i < sizeof examples / sizeof *examples; i++)
        check_leads(examples[i][1], "http://a/b/c/d;p?q", examples[i][0]);
}

TEST(a_location_resolves_from_a_url_with_no_path) {
    check_leads("https://game.example:8443/news", "https://game.example:8443", "news");
    check_leads("https://game.example/news", "https://game.example?page=/1#top", "news");
    check_leads("https://game.example?page=2", "https://game.example?page=1", "?page=2");
    check_leads("https://game.example/", "https://game.example", "/");
}

TEST(what_a_url_may_not_hold_is_encoded_in_a_location) {
    check_leads("https://game.example/a%20b%C3%A9%7B%25?c=%22", "https://game.example/", "/a b\xc3\xa9{%25?c=\"");
}

TEST(a_server_is_the_same_with_its_scheme_host_and_port) {
    CHECK(cog_network_has_same_server("https://game.example/a", "HTTPS://Game.example/b?c"));
    CHECK(cog_network_has_same_server("https://game.example", "https://game.example?c"));
    CHECK(!cog_network_has_same_server("https://game.example/a", "http://game.example/a"));
    CHECK(!cog_network_has_same_server("https://game.example/a", "https://game.example:8443/a"));
    CHECK(!cog_network_has_same_server("https://game.example/a", "https://game.example.org/a"));
    CHECK(!cog_network_has_same_server("https://game.example/a", "https://game.exampl"));
}
