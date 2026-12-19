#include "sk_access.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"

int ska_request_body(char *buf, size_t n, const char *client_id, const char *description)
{
    cJSON *o = cJSON_CreateObject();
    if (!o) return -1;
    cJSON_AddStringToObject(o, "clientId", client_id);
    cJSON_AddStringToObject(o, "description", description);
    cJSON_AddStringToObject(o, "permissions", "readwrite");
    bool ok = cJSON_PrintPreallocated(o, buf, (int)n, false);
    cJSON_Delete(o);
    return ok ? (int)strlen(buf) : -1;
}

/* A token goes into an HTTP header: printable ASCII only, and it must fit. */
static bool token_ok(const char *t)
{
    size_t n = strlen(t);
    if (n == 0 || n >= SKA_TOKEN_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        if (t[i] <= ' ' || t[i] > '~') return false;
    }
    return true;
}

void ska_parse(bool polling, int http_status, const char *body, size_t len, ska_reply_t *out)
{
    memset(out, 0, sizeof(*out));
    out->result = SKA_ERROR;
    out->status = http_status;
    if (!polling && http_status == 404) { out->result = SKA_NOT_NEEDED; return; }
    if (polling && (http_status == 404 || http_status == 500)) { out->result = SKA_GONE; return; }
    if (!body || len == 0) return;

    cJSON *root = cJSON_ParseWithLength(body, len);
    if (!root) return;
    const cJSON *state = cJSON_GetObjectItem(root, "state");
    const cJSON *code = cJSON_GetObjectItem(root, "statusCode");
    if (cJSON_IsNumber(code)) out->status = code->valueint;

    if (cJSON_IsString(state) && strcmp(state->valuestring, "PENDING") == 0) {
        const cJSON *href = cJSON_GetObjectItem(root, "href");
        /* only a path on the same server, never a URL somewhere else */
        if (cJSON_IsString(href) && href->valuestring[0] == '/' && strlen(href->valuestring) < SKA_HREF_MAX &&
            !strchr(href->valuestring, ' ')) {
            snprintf(out->href, sizeof(out->href), "%s", href->valuestring);
            out->result = SKA_PENDING;
        }
    } else if (cJSON_IsString(state) && strcmp(state->valuestring, "COMPLETED") == 0) {
        const cJSON *ar = cJSON_GetObjectItem(root, "accessRequest");
        const cJSON *perm = cJSON_GetObjectItem(ar, "permission");
        const cJSON *tok = cJSON_GetObjectItem(ar, "token");
        const cJSON *msg = cJSON_GetObjectItem(root, "message");
        if (out->status == 200 && cJSON_IsString(perm) && strcmp(perm->valuestring, "APPROVED") == 0) {
            if (cJSON_IsString(tok) && token_ok(tok->valuestring)) {
                snprintf(out->token, sizeof(out->token), "%s", tok->valuestring);
                out->result = SKA_APPROVED;
            }
        } else if (out->status == 200 && cJSON_IsString(perm) && strcmp(perm->valuestring, "DENIED") == 0) {
            out->result = SKA_DENIED;
        } else if (out->status == 403) {
            out->result = SKA_REFUSED;
        } else if (out->status == 400 && cJSON_IsString(msg) && strstr(msg->valuestring, "already requested")) {
            out->result = SKA_DUPLICATE;
        }
    }
    cJSON_Delete(root);
}

const char *sk_auth_text(sk_auth_t a)
{
    switch (a) {
    case SK_AUTH_OPEN:     return "security off";
    case SK_AUTH_MANUAL:   return "token from menuconfig";
    case SK_AUTH_PENDING:  return "approve this display in Signal K admin > Security > Access Requests";
    case SK_AUTH_GRANTED:  return "access granted";
    case SK_AUTH_READONLY: return "read-only access: allow read/write in Signal K admin > Security > Devices";
    case SK_AUTH_DENIED:   return "access denied in Signal K admin";
    case SK_AUTH_REFUSED:  return "the server takes no device access requests (Security settings)";
    default:               return "";
    }
}
