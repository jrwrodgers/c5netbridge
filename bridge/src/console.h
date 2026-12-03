/* Configuration console: line commands over the board's USB-C port
 * and the TCP console port. GPL-3.0-or-later. */
#pragma once

typedef void (*console_out_t)(void *ctx, const char *text);
/* One command line (no newline). Replies through out(ctx, text). */
void console_handle(const char *line, console_out_t out, void *ctx);
/* The console on the USB-C port: the S3's USB Serial/JTAG, when it isn't a USB
 * host (LINK UART), or the P4's UART0. */
void console_local_start(void);
