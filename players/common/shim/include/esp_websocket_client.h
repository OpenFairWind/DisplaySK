#pragma once
/* The esp_websocket_client 1.9 API subset sk_client.c uses, for ws:// and wss:// on POSIX/Windows (player shim). */
#include <stdbool.h>
#include "esp_err.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"

typedef struct shim_ws *esp_websocket_client_handle_t;
typedef struct {
    const char *uri;
    const char *headers;          /* "Name: value\r\n" lines */
    int buffer_size;
    int task_stack;
    int reconnect_timeout_ms;
    int network_timeout_ms;
    int ping_interval_sec;
    int pingpong_timeout_sec;
    bool enable_close_reconnect;                  /* false: a close frame from the server ends the client, as the component does */
    esp_err_t (*crt_bundle_attach)(void *conf);   /* wss://: sets the certificate check */
    bool skip_cert_common_name_check;             /* no name check and no SNI, as esp-tls */
} esp_websocket_client_config_t;

typedef enum {
    WEBSOCKET_EVENT_ANY = -1,
    WEBSOCKET_EVENT_ERROR = 0,
    WEBSOCKET_EVENT_CONNECTED,
    WEBSOCKET_EVENT_DISCONNECTED,
    WEBSOCKET_EVENT_DATA,
    WEBSOCKET_EVENT_CLOSED,
} esp_websocket_event_id_t;

typedef enum {
    WEBSOCKET_ERROR_TYPE_NONE = 0,
    WEBSOCKET_ERROR_TYPE_TCP_TRANSPORT,
    WEBSOCKET_ERROR_TYPE_PONG_TIMEOUT,
    WEBSOCKET_ERROR_TYPE_HANDSHAKE,
    WEBSOCKET_ERROR_TYPE_SERVER_CLOSE,
} esp_websocket_error_type_t;

typedef struct {
    esp_websocket_error_type_t error_type;
    int esp_ws_handshake_status_code;
} esp_websocket_error_codes_t;

typedef struct {
    const char *data_ptr;
    int data_len;
    bool fin;
    uint8_t op_code;
    esp_websocket_client_handle_t client;
    void *user_context;
    int payload_len;
    int payload_offset;
    esp_websocket_error_codes_t error_handle;
} esp_websocket_event_data_t;

esp_websocket_client_handle_t esp_websocket_client_init(const esp_websocket_client_config_t *cfg);
esp_err_t esp_websocket_register_events(esp_websocket_client_handle_t c, esp_websocket_event_id_t ev,
                                        esp_event_handler_t handler, void *arg);
esp_err_t esp_websocket_client_start(esp_websocket_client_handle_t c);
esp_err_t esp_websocket_client_stop(esp_websocket_client_handle_t c);
esp_err_t esp_websocket_client_destroy(esp_websocket_client_handle_t c);
esp_err_t esp_websocket_client_set_uri(esp_websocket_client_handle_t c, const char *uri);
bool esp_websocket_client_is_connected(esp_websocket_client_handle_t c);
int esp_websocket_client_send_text(esp_websocket_client_handle_t c, const char *data, int len, TickType_t timeout);
