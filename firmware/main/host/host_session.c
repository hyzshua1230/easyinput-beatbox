#include "host_session.h"

#include "esp_timer.h"

#include <string.h>

void host_session_init(host_session_t *session, uint32_t session_id,
                       host_transport_type_t transport_type, host_session_send_fn send,
                       void *context)
{
    if (session == NULL) {
        return;
    }
    memset(session, 0, sizeof(*session));
    session->session_id = session_id;
    session->transport_type = transport_type;
    session->connected = true;
    session->last_rx_us = esp_timer_get_time();
    session->last_tx_us = session->last_rx_us;
    session->context = context;
    session->send = send;
}

void host_session_disconnect(host_session_t *session)
{
    if (session != NULL) {
        session->connected = false;
    }
}

void host_session_note_rx(host_session_t *session)
{
    if (session != NULL) {
        session->last_rx_us = esp_timer_get_time();
    }
}

void host_session_note_tx(host_session_t *session)
{
    if (session != NULL) {
        session->last_tx_us = esp_timer_get_time();
    }
}
