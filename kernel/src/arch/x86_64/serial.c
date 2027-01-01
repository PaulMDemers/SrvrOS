#include <srvros/latency.h>
#include <srvros/console.h>
#include <srvros/keyboard.h>
#include <srvros/process.h>
#include <srvros/serial.h>

#include "io.h"

#define COM1 0x3f8
#define SERIAL_BUFFER_SIZE 128
#define SERIAL_IER_RX_AVAILABLE 0x01
#define SERIAL_LSR_DATA_READY 0x01
#define SERIAL_LSR_TX_EMPTY 0x20
#define SERIAL_MCR_NORMAL 0x0b
#define SERIAL_MCR_LOOPBACK 0x1e
#define SERIAL_PROBE_BYTE 0xae
#ifndef SERIAL_TX_SPIN_LIMIT
#define SERIAL_TX_SPIN_LIMIT 1000000
#endif

static bool serial_ready, tx_stalled;
static char rx_buffer[SERIAL_BUFFER_SIZE];
static volatile uint64_t rx_read_index;
static volatile uint64_t rx_write_index;
static uint64_t serial_irq_save(void);
static void serial_irq_restore(uint64_t flags);

static bool rx_data_ready(void) {
    return (inb(COM1 + 5) & SERIAL_LSR_DATA_READY) != 0;
}

static void push_rx_char(char c) {
    /* Preserve CR for the TTY line discipline (ICRNL). */
    unsigned signal=console_input_signal(c);
    if (signal && process_interrupt_foreground(signal)) {
        if(console_flush_signals())rx_read_index=rx_write_index;
        keyboard_wake_waiters();
        return;
    }

    uint64_t next = (rx_write_index + 1) % SERIAL_BUFFER_SIZE;
    if (next == rx_read_index) {
        return;
    }

    rx_buffer[rx_write_index] = c;
    rx_write_index = next;
    keyboard_wake_waiters();
}

static void drain_rx_fifo(void) {
    while (serial_ready && rx_data_ready()) {
        push_rx_char((char)inb(COM1));
    }
}

bool serial_init(void) {
    serial_ready = false;
    tx_stalled = false;
    rx_read_index = 0;
    rx_write_index = 0;

    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x80);
    outb(COM1 + 0, 0x03);
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03);
    outb(COM1 + 2, 0xc7);
    outb(COM1 + 4, SERIAL_MCR_LOOPBACK);
    outb(COM1, SERIAL_PROBE_BYTE);
    if (inb(COM1) != SERIAL_PROBE_BYTE) {
        outb(COM1 + 4, 0x00);
        return false;
    }
    outb(COM1 + 4, SERIAL_MCR_NORMAL);

    serial_ready = true;
    return true;
}

void serial_enable_interrupts(void) {
    if (!serial_ready) {
        return;
    }

    drain_rx_fifo();
    outb(COM1 + 1, SERIAL_IER_RX_AVAILABLE);
    console_write("serial: com1 rx irq enabled\n");
}

void serial_handle_irq(void) {
    drain_rx_fifo();
}

bool serial_has_char(void) {
    return rx_read_index != rx_write_index || (serial_ready && rx_data_ready());
}

bool serial_try_read_char(char *out) {
    if (out == 0) {
        return false;
    }

    /* Polling and the RX interrupt share the UART and ring. An interrupt
     * between reading a UART byte and enqueuing it can otherwise reverse
     * that byte with the next one handled by the interrupt. */
    uint64_t flags = serial_irq_save();
    drain_rx_fifo();
    if (rx_read_index == rx_write_index) {
        serial_irq_restore(flags);
        return false;
    }

    *out = rx_buffer[rx_read_index];
    rx_read_index = (rx_read_index + 1) % SERIAL_BUFFER_SIZE;
    serial_irq_restore(flags);
    return true;
}

static bool tx_empty(void) {
    return (inb(COM1 + 5) & SERIAL_LSR_TX_EMPTY) != 0;
}

static uint64_t serial_irq_save(void) {
#ifdef SRVROS_SERIAL_HOST_TEST
    return test_irq_save();
#else
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    latency_enter(LATENCY_SERIAL);
    return flags;
#endif
}
static void serial_irq_restore(uint64_t flags) {
#ifdef SRVROS_SERIAL_HOST_TEST
    test_irq_restore(flags);
#else
    latency_leave(LATENCY_SERIAL);
    if (flags & (1ull << 9)) __asm__ volatile ("sti" : : : "memory");
#endif
}

void serial_putc(char c) {
    if (!serial_ready) return;
    if (c == '\n') serial_putc('\r');
    /* A transmit timeout is not a failed device probe. Keep receiving input,
     * and while stalled use one readiness check per later byte rather than
     * repeating the full spin budget. The first ready byte resumes output. */
    uint64_t limit=tx_stalled?1:SERIAL_TX_SPIN_LIMIT;
    for (uint64_t spins = 0; spins < limit; spins++) {
        /* Test and write atomically, but allow interrupts/preemption between
         * attempts when the caller permits them. Never force-enable IRQs in an
         * interrupt handler, early boot, or another subsystem's critical section. */
        uint64_t flags = serial_irq_save();
        if (!serial_ready) { serial_irq_restore(flags); return; }
        if (tx_empty()) {
            tx_stalled=false;
            outb(COM1, (uint8_t)c);
            serial_irq_restore(flags);
            return;
        }
        serial_irq_restore(flags);
        __asm__ volatile ("pause");
    }
    uint64_t flags = serial_irq_save();
    tx_stalled = true;
    serial_irq_restore(flags);
}

void serial_write(const char *s) {
    while (*s != '\0') {
        serial_putc(*s++);
    }
}
