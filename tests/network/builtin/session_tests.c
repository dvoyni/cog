// Apple's NSURLSession (network/builtin/apple/request.m): where cog follows a redirect to, and that a header meant for
// one server goes to no other.

#include "cog.h"
#include "test.h"

#if defined(__APPLE__)

#include "network/server.h"

static cog_request get_with_authorization(const char *path) {
    cog_request_header authorization = {"Authorization", "Bearer 1"};
    return send_and_wait((cog_request_desc){
        .url = format_server_url("http", path), .headers = &authorization, .header_count = 1});
}

TEST_WITH_SERVER(a_redirect_to_another_server_leaves_authorization_out) {
    cog_request request = get_with_authorization("/redirect-to/localhost");
    CHECK_EQ_INT(200, network_api->request_get_status(request));
    CHECK(strstr(read_text(request), "\nhost: localhost:"));
    CHECK(!strstr(read_text(request), "\nauthorization:"));
    network_api->request_close(request);
}

// The server's certificate, which no one trusts, is what fails it, NSURLErrorServerCertificateUntrusted, so it was asked.
TEST_WITH_SERVER(a_redirect_from_http_to_https_is_followed) {
    cog_request request = get_with_authorization("/redirect-to/https");
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    CHECK(strstr(warnings.last, "NSURLErrorDomain -1202"));
    network_api->request_close(request);
}

// NSURLSession would read an answer out of the address itself.
TEST_WITH_SERVER(a_redirect_to_no_server_fails) {
    cog_request request = get_with_authorization("/redirect-to/data");
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    CHECK(strstr(warnings.last, "redirected to neither https:// nor http://"));
    network_api->request_close(request);
}

#endif
