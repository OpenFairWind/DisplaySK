/* gcc -I../firmware/main -Isim/.build/cJSON test_access.c ../firmware/main/sk_access.c sim/.build/cJSON/cJSON.c && ./a.out
   Replies as signalk-server 2.38 sends them (requestResponse.js createReply, tokensecurity.js). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "sk_access.h"

static ska_reply_t parse(bool polling, int http, const char *body)
{
    ska_reply_t r;
    memset(&r, 0x55, sizeof r);   /* parse must set every field it reports */
    ska_parse(polling, http, body, body ? strlen(body) : 0, &r);
    return r;
}

int main(void)
{
    char b[256];
    int n = ska_request_body(b, sizeof b, "mast-display-mast-a1b2c3", "Mast display \"mast\"");
    assert(n > 0 && (size_t)n == strlen(b));
    assert(strcmp(b, "{\"clientId\":\"mast-display-mast-a1b2c3\",\"description\":\"Mast display \\\"mast\\\"\","
                     "\"permissions\":\"readwrite\"}") == 0);
    assert(ska_request_body(b, 20, "x", "y") == -1);

    /* POST: 202 pending */
    ska_reply_t r = parse(false, 202,
        "{\"state\":\"PENDING\",\"requestId\":\"358b5f32-76bf-4b33-8b23-10a330827185\",\"statusCode\":202,"
        "\"href\":\"/signalk/v1/requests/358b5f32-76bf-4b33-8b23-10a330827185\",\"ip\":\"192.168.1.193\"}");
    assert(r.result == SKA_PENDING && r.status == 202);
    assert(strcmp(r.href, "/signalk/v1/requests/358b5f32-76bf-4b33-8b23-10a330827185") == 0);

    /* POST: security off */
    r = parse(false, 404, "{\"message\":\"Access requests not available. Server security is not enabled.\"}");
    assert(r.result == SKA_NOT_NEEDED && r.status == 404);

    /* POST: already pending (after a reboot), and device requests switched off */
    r = parse(false, 400, "{\"state\":\"COMPLETED\",\"statusCode\":400,\"message\":"
                          "\"A device with clientId 'mast-display-mast-a1b2c3' has already requested access\"}");
    assert(r.result == SKA_DUPLICATE && r.status == 400);
    r = parse(false, 403, "{\"state\":\"COMPLETED\",\"statusCode\":403}");
    assert(r.result == SKA_REFUSED);
    r = parse(false, 400, "{\"state\":\"COMPLETED\",\"statusCode\":400}");   /* bad request */
    assert(r.result == SKA_ERROR);
    r = parse(false, 503, "Too many pending access requests");
    assert(r.result == SKA_ERROR && r.status == 503);

    /* GET href: still pending, approved, denied, gone */
    r = parse(true, 200, "{\"state\":\"PENDING\",\"requestId\":\"x\",\"statusCode\":202,\"href\":\"/signalk/v1/requests/x\"}");
    assert(r.result == SKA_PENDING && strcmp(r.href, "/signalk/v1/requests/x") == 0);
    r = parse(true, 200, "{\"state\":\"COMPLETED\",\"requestId\":\"x\",\"statusCode\":200,"
                         "\"accessRequest\":{\"permission\":\"APPROVED\",\"token\":\"eyJhbGciOi.J9.sig\"}}");
    assert(r.result == SKA_APPROVED && strcmp(r.token, "eyJhbGciOi.J9.sig") == 0);
    r = parse(true, 200, "{\"state\":\"COMPLETED\",\"statusCode\":200,\"accessRequest\":{\"permission\":\"DENIED\"}}");
    assert(r.result == SKA_DENIED && r.token[0] == 0);
    r = parse(true, 500, "Unable to check request: not found");
    assert(r.result == SKA_GONE);

    /* hostile or broken replies: never APPROVED without a usable token */
    r = parse(true, 200, "{\"state\":\"COMPLETED\",\"statusCode\":200,\"accessRequest\":{\"permission\":\"APPROVED\"}}");
    assert(r.result == SKA_ERROR);
    r = parse(true, 200, "{\"state\":\"COMPLETED\",\"statusCode\":200,\"accessRequest\":{\"permission\":\"APPROVED\",\"token\":\"\"}}");
    assert(r.result == SKA_ERROR);
    r = parse(true, 200, "{\"state\":\"COMPLETED\",\"statusCode\":200,\"accessRequest\":{\"permission\":\"APPROVED\","
                         "\"token\":\"abc\\r\\nX-Evil: 1\"}}");   /* would inject an HTTP header */
    assert(r.result == SKA_ERROR);
    {
        static char big[2 * SKA_TOKEN_MAX + 200];
        int k = snprintf(big, sizeof big, "{\"state\":\"COMPLETED\",\"statusCode\":200,\"accessRequest\":{\"permission\":\"APPROVED\",\"token\":\"");
        memset(big + k, 'a', 2 * SKA_TOKEN_MAX);
        strcpy(big + k + 2 * SKA_TOKEN_MAX, "\"}}");
        r = parse(true, 200, big);
        assert(r.result == SKA_ERROR);   /* too long to store: not truncated */
    }
    r = parse(false, 202, "{\"state\":\"PENDING\",\"href\":\"http://evil.example/x\"}");
    assert(r.result == SKA_ERROR);   /* only a server-relative path is polled */
    r = parse(false, 202, "{\"state\":\"PENDING\"}");
    assert(r.result == SKA_ERROR);
    r = parse(false, 202, "not json");
    assert(r.result == SKA_ERROR);
    r = parse(false, 202, NULL);
    assert(r.result == SKA_ERROR);
    r = parse(false, 0, NULL);       /* no answer at all */
    assert(r.result == SKA_ERROR && r.status == 0);

    printf("access request tests passed\n");
    return 0;
}
