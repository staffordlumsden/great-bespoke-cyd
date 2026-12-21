#ifndef DECK_TRANSPORT_UART_H
#define DECK_TRANSPORT_UART_H

#include "deck_protocol.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool deck_transport_uart_init(uint32_t baud);
bool deck_transport_uart_set_baud(uint32_t baud);

/* Non-blocking poll for one complete decoded inbound message.
 * Returns true if out contains a valid parsed message. */
bool deck_transport_uart_poll(deck_msg_t *out);

/* Sends an encoded NDJSON line over UART0. */
bool deck_transport_uart_send(const char *line, int len);

#ifdef __cplusplus
}
#endif

#endif /* DECK_TRANSPORT_UART_H */
