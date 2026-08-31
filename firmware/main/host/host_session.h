#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HOST_WEBSOCKET_SESSION_MAX 4
#define HOST_SESSION_MAX (1 + HOST_WEBSOCKET_SESSION_MAX)

typedef enum {
    HOST_TRANSPORT_USB = 0,
    HOST_TRANSPORT_WEBSOCKET = 1,
} host_transport_type_t;

typedef struct host_session host_session_t;

typedef int (*host_session_send_fn)(host_session_t *session, const uint8_t *data, size_t len);

struct host_session {
    uint32_t session_id;
    host_transport_type_t transport_type;
    bool connected;
    int64_t last_rx_us;
    int64_t last_tx_us;
    void *context;
    host_session_send_fn send;
};

void host_session_init(host_session_t *session, uint32_t session_id,
                       host_transport_type_t transport_type, host_session_send_fn send,
                       void *context);
void host_session_disconnect(host_session_t *session);
void host_session_note_rx(host_session_t *session);
void host_session_note_tx(host_session_t *session);

#ifdef __cplusplus
}
#endif
