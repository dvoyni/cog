// Linux's libcurl (network/builtin/linux/curl.h): loaded by the first request and not before, by its second name where
// the first is missing, and without either, each request failed and why said once; and an exit with requests in flight.

#include "cog.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "network/server.h"
#include "network/builtin/linux/curl.h"

#include <dlfcn.h>

static const char no_such_library[] = "libcog-test-no-such-library.so.4";

static bool is_library_loaded(const char *name) {
    void *library = dlopen(name, RTLD_NOW | RTLD_NOLOAD);
    if (library) dlclose(library);
    return library;
}

TEST_WITH_SERVER(libcurl_is_loaded_by_the_first_request_and_not_before) {
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK(!is_library_loaded(cog_curl_libraries[0]) && !is_library_loaded(cog_curl_libraries[1]));
    cog_request request = get_from_server("/status/200");
    CHECK_EQ_INT(200, network_api->request_get_status(request));
    CHECK(is_library_loaded(cog_curl_libraries[0]) || is_library_loaded(cog_curl_libraries[1]));
    network_api->request_close(request);
}

TEST_WITH_SERVER(libcurl_is_loaded_by_its_second_name_where_the_first_is_missing) {
    // Whichever this machine has, as the second.
    if (!dlopen(cog_curl_libraries[1], RTLD_NOW | RTLD_LOCAL)) cog_curl_libraries[1] = cog_curl_libraries[0];
    cog_curl_libraries[0] = no_such_library;
    cog_request request = get_from_server("/status/200");
    CHECK_EQ_INT(200, network_api->request_get_status(request));
    CHECK_EQ_INT(0, warnings.count);
    network_api->request_close(request);
}

// Handshakes under way at every moment, so that the exit comes in the middle of some.
TEST_CHILD(exits_with_requests_in_flight) {
    cog_core_builtin_register();
    cog_network_builtin_register();
    test_get_apis();
    core_api->set_log_level(COG_LOG_FATAL); // the certificate is refused
    cog_request_desc desc = {.url = format_server_url("https", "/hold/exit")};
    cog_request requests[8];
    for (int round = 0; round <= 200; round++)
        for (int i = 0; i < 8; i++) {
            if (round > 0) network_api->request_close(requests[i]);
            requests[i] = network_api->request_send(&desc);
        }
}

TEST(a_process_exits_with_requests_in_flight) {
    REQUIRE_SERVER();
    struct test_child child;
    SPAWN(exits_with_requests_in_flight, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(sends_without_libcurl) {
    cog_core_builtin_register();
    cog_network_builtin_register();
    test_get_apis();
    cog_curl_libraries[0] = cog_curl_libraries[1] = no_such_library;
    for (int i = 0; i < 3; i++) {
        cog_request request = network_api->request_send(&(cog_request_desc){.url = "http://127.0.0.1:1/"});
        while (network_api->request_get_state(request) == COG_REQUEST_PENDING) {}
        CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
        network_api->request_close(request);
    }
}

TEST(without_libcurl_each_request_fails_and_why_is_said_once) {
    struct test_child child;
    SPAWN(sends_without_libcurl, &child);
    CHECK_EQ_INT(0, child.exit_code);
    static const char why[] = "WARN: network: nothing is sent, since libcurl could not be loaded: ";
    CHECK(strncmp(why, child.output, strlen(why)) == 0);
    CHECK(!strstr(child.output + 1, why));
    const char *failure = child.output;
    for (int i = 0; i < 3; i++) {
        failure = strstr(failure, "WARN: network: GET http://127.0.0.1:1/: libcurl could not be loaded\n");
        CHECK(failure != nullptr);
        failure++;
    }
}

#endif
