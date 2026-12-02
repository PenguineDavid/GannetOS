/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/arch/aarch64/uart.h"
#include "kernel/arch/aarch64/board.h"
#include "kernel/arch/aarch64/mbox.h"
#include "kernel/arch/aarch64/pl011_baud.h"
#include "asm/mmio.h"

#define UART_DR    (UART0_BASE + 0x00)
#define UART_FR    (UART0_BASE + 0x18)
#define UART_IBRD  (UART0_BASE + 0x24)
#define UART_FBRD  (UART0_BASE + 0x28)
#define UART_LCRH  (UART0_BASE + 0x2C)
#define UART_CR    (UART0_BASE + 0x30)
#define UART_IMSC  (UART0_BASE + 0x38)
#define UART_ICR   (UART0_BASE + 0x44)

#define FR_TXFF (1u << 5)
#define FR_RXFE (1u << 4)

#define UART_CLOCK_HZ 48000000u
#define UART_BAUD     115200u

#define GPFSEL1 (GPIO_BASE + 0x04)
#define GPPUD     (GPIO_BASE + 0x94)   /* BCM2837 pull control */
#define GPPUDCLK0 (GPIO_BASE + 0x98)
#define GPIO_PUP_PDN_CNTRL_REG0 (GPIO_BASE + 0xE4)   /* BCM2711 pull control */

static int ready;
static int tx_stuck;   /* set once the transmit FIFO failed to drain */

#define TX_SPIN_LIMIT 200000u

#if !defined(BOARD_RPI4)
static void spin_cycles(unsigned n)
{
    while (n--)
    {
        __asm__ volatile("nop");
    }
}
#endif

/* GPIO14/15 to ALT0 (the PL011 TXD0/RXD0 function) with pulls disabled. */
static void route_pins(void)
{
    uint32_t sel = mmio_read32(GPFSEL1);
    sel &= ~((7u << 12) | (7u << 15));
    sel |= (4u << 12) | (4u << 15);              /* 0b100 = ALT0 */
    mmio_write32(GPFSEL1, sel);

#if defined(BOARD_RPI4)
    /* Two bits per pin, 0 = no pull. GPIO14 is bits 29:28, GPIO15 is 31:30. */
    uint32_t pull = mmio_read32(GPIO_PUP_PDN_CNTRL_REG0);
    pull &= ~((3u << 28) | (3u << 30));
    mmio_write32(GPIO_PUP_PDN_CNTRL_REG0, pull);
#else
    /* The older clocked sequence: set the control, wait, clock it into the
       two pins, wait, then release both. */
    mmio_write32(GPPUD, 0);
    spin_cycles(150);
    mmio_write32(GPPUDCLK0, (1u << 14) | (1u << 15));
    spin_cycles(150);
    mmio_write32(GPPUDCLK0, 0);
#endif
}

void uart_init(void)
{
    /* Without this the divisor below would assume a clock the firmware may
       not have set. The reply is ignored on purpose: QEMU may not implement
       the tag, and 48 MHz is the firmware default anyway. */
    static volatile uint32_t clock_msg[MBOX_CLOCK_WORDS + 3] __attribute__((aligned(16)));
    mbox_clock_build(clock_msg, MBOX_CLOCK_UART, UART_CLOCK_HZ);
    (void)mbox_call(clock_msg, MBOX_CH_PROP);

    mmio_write32(UART_CR, 0);
    route_pins();
    mmio_write32(UART_ICR, 0x7FF);

    uint32_t ibrd = 26, fbrd = 3;   /* 48 MHz at 115200; the call below recomputes */
    (void)pl011_baud_divisors(UART_CLOCK_HZ, UART_BAUD, &ibrd, &fbrd);
    mmio_write32(UART_IBRD, ibrd);
    mmio_write32(UART_FBRD, fbrd);
    mmio_write32(UART_LCRH, (3u << 5) | (1u << 4));      /* 8 bits, FIFOs on */
    mmio_write32(UART_IMSC, 0);                           /* polled for now */
    mmio_write32(UART_CR, (1u << 0) | (1u << 8) | (1u << 9)); /* UART, TX, RX */
    ready = 1;
}

int uart_ready(void)
{
    return ready;
}

void uart_putc(char c)
{
    /* If the UART's clock is gated or it was never enabled, the FIFO fills
       after 16 characters and never drains. Waiting forever there would hang
       the whole kernel before it ever draws anything, so give up after a
       bounded wait and drop output from then on. */
    if (tx_stuck)
    {
        return;
    }
    for (uint32_t spin = 0; mmio_read32(UART_FR) & FR_TXFF; spin++)
    {
        if (spin > TX_SPIN_LIMIT)
        {
            tx_stuck = 1;
            return;
        }
    }
    mmio_write32(UART_DR, (uint32_t)(unsigned char)c);
}

void uart_puts(const char *s)
{
    while (*s)
    {
        if (*s == '\n')
        {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
}

void uart_puthex(uint64_t value)
{
    uart_puts("0x");
    for (int shift = 60; shift >= 0; shift -= 4)
    {
        uart_putc("0123456789abcdef"[(value >> shift) & 0xF]);
    }
}

void uart_putdec(uint64_t value)
{
    char digits[21];
    int n = 0;
    do
    {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (n--)
    {
        uart_putc(digits[n]);
    }
}

int uart_getc_nonblocking(void)
{
    if (mmio_read32(UART_FR) & FR_RXFE)
    {
        return -1;
    }
    return (int)(mmio_read32(UART_DR) & 0xFF);
}
