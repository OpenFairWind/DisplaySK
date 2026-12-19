#pragma once
/* Signal K device access request (pure logic, host-tested).

   With security on, a device POSTs /signalk/v1/access/requests
   {clientId, description, permissions} and polls the href it gets back until
   an admin approves or denies it (Signal K admin > Security > Access Requests).
   The reply shapes are those of signalk-server 2.38 (requestResponse.js). */
#include <stdbool.h>
#include <stddef.h>

#define SKA_TOKEN_MAX 1024   /* a device JWT is ~200-300 bytes */
#define SKA_HREF_MAX  96

typedef enum {
    SKA_NOT_NEEDED,   /* 404: security is off, no token needed */
    SKA_PENDING,      /* waiting for an admin; poll href */
    SKA_APPROVED,     /* token holds the device token */
    SKA_DENIED,       /* an admin said no */
    SKA_DUPLICATE,    /* a request from this clientId is already pending */
    SKA_GONE,         /* the request is unknown (server restarted, or older than 1 h) */
    SKA_REFUSED,      /* the server takes no device requests (403) */
    SKA_ERROR,        /* anything else: try again later */
} ska_result_t;

typedef struct {
    ska_result_t result;
    int status;                    /* HTTP status, or the reply's statusCode */
    char href[SKA_HREF_MAX];       /* where to poll (PENDING) */
    char token[SKA_TOKEN_MAX];     /* APPROVED */
} ska_reply_t;

/* JSON body for the POST. Returns its length, or -1 if it does not fit. */
int ska_request_body(char *buf, size_t n, const char *client_id, const char *description);

/* Read a reply to the POST (polling = false) or to a GET of href (polling = true). */
void ska_parse(bool polling, int http_status, const char *body, size_t len, ska_reply_t *out);

/* Access state of the display, for the screen. */
typedef enum {
    SK_AUTH_UNKNOWN,    /* not asked yet (no server found) */
    SK_AUTH_OPEN,       /* security off: no token needed */
    SK_AUTH_MANUAL,     /* token from menuconfig */
    SK_AUTH_PENDING,    /* waiting for an admin to approve the request */
    SK_AUTH_GRANTED,    /* token stored */
    SK_AUTH_READONLY,   /* token, but writes are refused (read-only access) */
    SK_AUTH_DENIED,     /* an admin denied the request */
    SK_AUTH_REFUSED,    /* the server takes no device access requests */
} sk_auth_t;

/* One line for the Settings screen and the log. */
const char *sk_auth_text(sk_auth_t a);
