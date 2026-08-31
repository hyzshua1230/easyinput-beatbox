#include "transport_usb.h"

#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_check.h"
#include "host_protocol.h"
#include "transport_manager.h"

#include <stdio.h>

static const char *TAG = "transport_usb";
static bool s_ready;
static host_session_t *s_session;

static int usb_send(host_session_t *session, const uint8_t *data, size_t len)
{
    (void)session;
    if (!s_ready || data == NULL || len == 0) {
        return -1;
    }
    const size_t written = fwrite(data, 1, len, stdout);
    (void)fwrite("\n", 1, 1, stdout);
    fflush(stdout);
    return written == len ? (int)written : -1;
}

esp_err_t transport_usb_init(void)
{
    if (!usb_serial_jtag_is_driver_installed()) {
        usb_serial_jtag_driver_config_t config = {
            .tx_buffer_size = 1024,
            .rx_buffer_size = 1024,
        };
        ESP_RETURN_ON_ERROR(usb_serial_jtag_driver_install(&config), TAG,
                            "USB Serial/JTAG driver");
    }
    usb_serial_jtag_vfs_use_driver();

    ESP_RETURN_ON_ERROR(transport_manager_register(HOST_TRANSPORT_USB, usb_send, NULL,
                                                   &s_session),
                        TAG, "USB session");
    s_ready = true;
    return ESP_OK;
}

bool transport_usb_ready(void)
{
    return s_ready && s_session != NULL && s_session->connected;
}

host_session_t *transport_usb_session(void)
{
    return transport_usb_ready() ? s_session : NULL;
}

void transport_usb_poll(void)
{
    if (!transport_usb_ready()) {
        return;
    }

    uint8_t chunk[128];
    while (true) {
        const int n = usb_serial_jtag_read_bytes((char *)chunk, sizeof(chunk), 0);
        if (n <= 0) {
            break;
        }
        host_protocol_receive(s_session, chunk, (size_t)n);
    }
}
