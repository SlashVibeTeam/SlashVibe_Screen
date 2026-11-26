#include "slashvibe_mic_uart_tx.h"

static bool drain_until(const slashvibe_mic_uart_tx_io_t *io, uint32_t deadline)
{
    const uint32_t remaining = slashvibe_mic_uart_remaining_ms(io->now_ms(io->context), deadline);
    return remaining && io->drain(remaining, io->context);
}

bool slashvibe_mic_uart_write_record_until(const slashvibe_mic_uart_tx_io_t *io,
                                           const uint8_t *wire, size_t length,
                                           uint32_t deadline_ms, bool *needs_delimiter)
{
    if (!io || !io->now_ms || !io->write_fifo || !io->drain ||
        !wire || !length || !needs_delimiter) return false;
    if (!drain_until(io, deadline_ms)) return false;
    if (*needs_delimiter) {
        const uint8_t delimiter = 0;
        if (!slashvibe_mic_uart_remaining_ms(io->now_ms(io->context), deadline_ms) ||
            io->write_fifo(&delimiter, 1, io->context) != 1 ||
            !drain_until(io, deadline_ms)) return false;
    }
    /* On any partial write/timeout, the next record first terminates the
     * damaged COBS record. Never join its bytes to a subsequent command. */
    *needs_delimiter = true;
    for (size_t offset = 0; offset < length;) {
        if (!slashvibe_mic_uart_remaining_ms(io->now_ms(io->context), deadline_ms)) return false;
        const int written = io->write_fifo(wire + offset, length - offset, io->context);
        if (written <= 0 || (size_t)written > length - offset) return false;
        offset += (size_t)written;
        if (!drain_until(io, deadline_ms)) return false;
    }
    *needs_delimiter = false;
    return true;
}

bool slashvibe_mic_uart_write_record(const slashvibe_mic_uart_tx_io_t *io,
                                     const uint8_t *wire, size_t length,
                                     uint32_t timeout_ms, bool *needs_delimiter)
{
    if (!io || !io->now_ms) return false;
    return slashvibe_mic_uart_write_record_until(io, wire, length,
        io->now_ms(io->context) + timeout_ms, needs_delimiter);
}
