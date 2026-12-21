#include "deck_transport_uart.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"

#include <string.h>

static deck_line_framer_t s_framer;
static bool s_ready = false;

bool deck_transport_uart_init(uint32_t baud) {
    if (s_ready) return true;
    deck_framer_init(&s_framer);

    esp_err_t err = uart_driver_install(UART_NUM_0, 2048, 0, 0, NULL, 0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return false;
    }
    if (baud != 115200 && baud != 460800) {
        baud = 115200;
    }
    uart_set_baudrate(UART_NUM_0, baud);
    s_ready = true;
    return true;
}

bool deck_transport_uart_set_baud(uint32_t baud) {
    if (!s_ready || (baud != 115200 && baud != 460800)) return false;
    return uart_set_baudrate(UART_NUM_0, baud) == ESP_OK;
}

bool deck_transport_uart_poll(deck_msg_t *out) {
    if (!s_ready || !out) return false;
    uint8_t chunk[64];
    for (;;) {
        int n = uart_read_bytes(UART_NUM_0, chunk, sizeof(chunk), 0);
        if (n <= 0) return false;
        for (int i = 0; i < n; ++i) {
            deck_line_status_t st = deck_framer_feed(&s_framer, chunk[i]);
            if (st == DECK_LINE_READY) {
                if (deck_protocol_parse(s_framer.buf, out)) {
                    return true;
                }
            }
        }
    }
}

bool deck_transport_uart_send(const char *line, int len) {
    if (!s_ready || !line || len <= 0) return false;
    int written = uart_write_bytes(UART_NUM_0, line, (size_t)len);
    return written == len;
}
