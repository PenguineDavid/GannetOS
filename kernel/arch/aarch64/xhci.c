/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Polled xHCI host controller driver, USB hub enumeration, and HID boot
   keyboard. Written for the Pi 4 / Pi 400: one VL805 controller whose USB 2
   root port carries a VIA hub, with the Pi 400's internal keyboard on one of
   that hub's ports. It is a minimum, not a general USB stack: no hot plug,
   no interrupts, no endpoint stall recovery beyond the control endpoint, and
   only the first boot keyboard found. Every stage is reported through the
   `say` callback so a failure shows on screen. */

#include "kernel/arch/aarch64/usb.h"
#include "kernel/arch/aarch64/xhci_defs.h"
#include "kernel/arch/aarch64/hid_keys.h"
#include "kernel/arch/aarch64/dma.h"
#include "kernel/arch/aarch64/delay.h"
#include "kernel/arch/aarch64/keyboard_poll.h"
#include "kernel/drivers/pit/pit.h"
#include "asm/mmio.h"

#define MAX_DEVS      8
#define RING_TRBS     64
#define XFER_BUF_SIZE 512
#define CMD_TIMEOUT_US   1000000u
#define XFER_TIMEOUT_US   500000u

/* Capability registers. */
#define CAP_HCSPARAMS1 0x04
#define CAP_HCSPARAMS2 0x08
#define CAP_HCCPARAMS1 0x10
#define CAP_DBOFF      0x14
#define CAP_RTSOFF     0x18
/* Operational registers. */
#define OP_USBCMD  0x00
#define OP_USBSTS  0x04
#define OP_CRCR    0x18
#define OP_DCBAAP  0x30
#define OP_CONFIG  0x38
#define OP_PORTSC(n) (0x400 + ((n) - 1) * 0x10)
/* Runtime: interrupter 0. */
#define RT_ERSTSZ 0x28
#define RT_ERSTBA 0x30
#define RT_ERDP   0x38

#define CMD_RS    (1u << 0)
#define CMD_HCRST (1u << 1)
#define STS_HCH   (1u << 0)
#define STS_CNR   (1u << 11)

typedef struct
{
    uint8_t slot;
    uint8_t speed;
    uint8_t root_port;
    uint8_t parent_slot;
    uint8_t parent_port;
    uint8_t depth;
    uint8_t is_hub;
    uint8_t nports;
    uint32_t route;
    xhci_ring_t ep0;
    uint8_t *in_ctx;
    uint8_t *out_ctx;
} udev_t;

static void (*say)(const char *);
static uintptr_t cap_base, op_base, rt_base, db_base;
static uint32_t ctx_size;
static uint32_t max_slots, max_ports;
static xhci_ring_t cmd_ring;
static xhci_evring_t ev_ring;
static uint64_t *dcbaa;
static uint8_t port_is_usb2[64];
static uint8_t *xfer_buf;
static udev_t devs[MAX_DEVS];
static int ndevs;

/* The keyboard being polled. */
static struct
{
    int active;
    uint8_t slot;
    uint8_t dci;
    xhci_ring_t ring;
    uint8_t *report;
    int reported_error;
} kbd;
static hid_state_t hid;
static uint8_t rep_usage;
static hid_event_t rep_event;
static uint32_t rep_deadline;

/* ---- small helpers ---- */

static uint32_t r32(uintptr_t a) { return mmio_read32(a); }
static void w32(uintptr_t a, uint32_t v) { mmio_write32(a, v); }
static void w64(uintptr_t a, uint64_t v)
{
    mmio_write32(a, (uint32_t)v);
    mmio_write32(a + 4, (uint32_t)(v >> 32));
}

static uint64_t phys(const void *p) { return (uint64_t)(uintptr_t)p; }

static void say_hex(const char *label, uint32_t value)
{
    char line[72];
    int n = 0;
    while (label[n] && n < 54)
    {
        line[n] = label[n];
        n++;
    }
    line[n++] = '0';
    line[n++] = 'x';
    for (int i = 28; i >= 0; i -= 4)
    {
        line[n++] = "0123456789abcdef"[(value >> i) & 0xF];
    }
    line[n] = '\0';
    say(line);
}

static uint32_t *ctx(uint8_t *base, unsigned index)
{
    return (uint32_t *)(base + (size_t)index * ctx_size);
}

/* ---- events ---- */

static void kbd_event(uint32_t code);

static int next_event(xhci_trb_t *t)
{
    if (!xhci_evring_pop(&ev_ring, t))
    {
        return 0;
    }
    /* Tell the controller how far we have read; bit 3 clears "event handler busy". */
    w64(rt_base + RT_ERDP, xhci_evring_deq_phys(&ev_ring) | 8u);
    return 1;
}

/* Events nobody is waiting for: key reports are delivered, the rest dropped. */
static void other_event(const xhci_trb_t *t)
{
    if (TRB_EVENT_TYPE(t->control) == TRB_EV_TRANSFER && kbd.active &&
        TRB_EVENT_SLOT(t->control) == kbd.slot && TRB_EVENT_EP(t->control) == kbd.dci)
    {
        kbd_event(TRB_EVENT_CODE(t->status));
    }
}

static int wait_cmd(uint32_t timeout_us, uint8_t *code, uint8_t *slot)
{
    uint64_t start = now_us();
    xhci_trb_t t;
    while (now_us() - start < timeout_us)
    {
        if (!next_event(&t))
        {
            continue;
        }
        if (TRB_EVENT_TYPE(t.control) == TRB_EV_CMD_DONE)
        {
            *code = (uint8_t)TRB_EVENT_CODE(t.status);
            *slot = (uint8_t)TRB_EVENT_SLOT(t.control);
            return 0;
        }
        other_event(&t);
    }
    return -1;
}

static int send_cmd(uint32_t p0, uint32_t p1, uint32_t control, uint8_t *code, uint8_t *slot)
{
    xhci_ring_push(&cmd_ring, p0, p1, 0, control);
    mmio_barrier();
    w32(db_base, 0);
    if (wait_cmd(CMD_TIMEOUT_US, code, slot) != 0)
    {
        say("USB: command timed out");
        return -1;
    }
    return 0;
}

static int wait_transfer(uint8_t slot, uint8_t dci, uint8_t *code)
{
    uint64_t start = now_us();
    xhci_trb_t t;
    while (now_us() - start < XFER_TIMEOUT_US)
    {
        if (!next_event(&t))
        {
            continue;
        }
        if (TRB_EVENT_TYPE(t.control) == TRB_EV_TRANSFER &&
            TRB_EVENT_SLOT(t.control) == slot && TRB_EVENT_EP(t.control) == dci)
        {
            *code = (uint8_t)TRB_EVENT_CODE(t.status);
            return 0;
        }
        other_event(&t);
    }
    return -1;
}

/* ---- control transfers ---- */

/* After a stall the default control endpoint is halted: reset it and point
   the ring's dequeue pointer at the next TRB we will write. */
static void recover_ep0(udev_t *d)
{
    uint8_t code, slot;
    (void)send_cmd(0, 0, TRB_TYPE(14) | TRB_SLOT(d->slot) | (1u << 16), &code, &slot);
    uint64_t deq = d->ep0.phys + (uint64_t)d->ep0.enq * sizeof(xhci_trb_t);
    (void)send_cmd((uint32_t)deq | d->ep0.cycle, (uint32_t)(deq >> 32),
                   TRB_TYPE(16) | TRB_SLOT(d->slot) | (1u << 16), &code, &slot);
}

/* One control request on the default endpoint. Data, if any, uses xfer_buf.
   Returns 0 on success, -1 on failure. */
static int ctrl(udev_t *d, uint8_t bm, uint8_t req, uint16_t value, uint16_t index,
                uint16_t len, int data_in)
{
    uint32_t trt = len ? (data_in ? TRT_IN : TRT_OUT) : TRT_NONE;
    if (len && data_in)
    {
        for (uint16_t i = 0; i < len; i++)
        {
            xfer_buf[i] = 0;
        }
    }
    xhci_ring_push(&d->ep0, XHCI_SETUP_P0(bm, req, value), XHCI_SETUP_P1(index, len), 8,
                   xhci_setup_control(trt));
    if (len)
    {
        xhci_ring_push(&d->ep0, (uint32_t)phys(xfer_buf), (uint32_t)(phys(xfer_buf) >> 32), len,
                       TRB_TYPE(TRB_DATA) | (data_in ? TRB_DIR_IN : 0));
    }
    xhci_ring_push(&d->ep0, 0, 0, 0, xhci_status_control(data_in, len != 0));
    mmio_barrier();
    w32(db_base + 4u * d->slot, 1);

    uint8_t code;
    if (wait_transfer(d->slot, 1, &code) != 0)
    {
        say("USB: control transfer timed out");
        return -1;
    }
    if (code != CC_SUCCESS && code != CC_SHORT_PACKET)
    {
        say_hex("USB: control transfer failed, code ", code);
        if (code == 6)
        {
            recover_ep0(d);
        }
        return -1;
    }
    return 0;
}

/* ---- device setup ---- */

static void fill_slot(const udev_t *d, uint32_t *slot, unsigned entries)
{
    slot[0] = xhci_slot_dw0(d->route, d->speed, d->is_hub, entries);
    slot[1] = xhci_slot_dw1(d->root_port, d->is_hub ? d->nports : 0);
    /* A low or full speed device behind a high speed hub is reached through
       that hub's transaction translator. */
    if (d->parent_slot && (d->speed == SPEED_LOW || d->speed == SPEED_FULL))
    {
        slot[2] = xhci_slot_dw2(d->parent_slot, d->parent_port);
    }
    else
    {
        slot[2] = 0;
    }
    slot[3] = 0;
}

static void zero_ctx(uint8_t *p, size_t bytes)
{
    for (size_t i = 0; i < bytes; i++)
    {
        p[i] = 0;
    }
}

static void fill_ep0(const udev_t *d, uint32_t *ep, uint32_t mps)
{
    ep[0] = 0;
    ep[1] = xhci_ep_dw1(3, EP_TYPE_CONTROL, mps);
    ep[2] = (uint32_t)(d->ep0.phys | 1u);
    ep[3] = (uint32_t)(d->ep0.phys >> 32);
    ep[4] = xhci_ep_dw4(8, 0);
}

static int enumerate(udev_t *d)
{
    uint8_t code, slot;
    if (send_cmd(0, 0, TRB_TYPE(TRB_ENABLE_SLOT), &code, &slot) != 0)
    {
        return -1;
    }
    if (code != CC_SUCCESS)
    {
        say_hex("USB: enable slot failed, code ", code);
        return -1;
    }
    d->slot = slot;
    d->out_ctx = dma_alloc(32u * ctx_size, 4096);
    d->in_ctx = dma_alloc(33u * ctx_size, 4096);
    void *ring = dma_alloc(RING_TRBS * sizeof(xhci_trb_t), 1024);
    if (!d->out_ctx || !d->in_ctx || !ring)
    {
        say("USB: out of DMA memory");
        return -1;
    }
    xhci_ring_init(&d->ep0, ring, phys(ring), RING_TRBS);
    dcbaa[slot] = phys(d->out_ctx);

    uint32_t mps = xhci_ep0_mps(d->speed);
    uint32_t *ictl = ctx(d->in_ctx, 0);
    ictl[1] = 0x3;                                  /* add slot context and EP0 */
    fill_slot(d, ctx(d->in_ctx, 1), 1);
    fill_ep0(d, ctx(d->in_ctx, 2), mps);
    if (send_cmd((uint32_t)phys(d->in_ctx), (uint32_t)(phys(d->in_ctx) >> 32),
                 TRB_TYPE(TRB_ADDRESS_DEVICE) | TRB_SLOT(slot), &code, &slot) != 0)
    {
        return -1;
    }
    if (code != CC_SUCCESS)
    {
        say_hex("USB: address device failed, code ", code);
        return -1;
    }
    delay_ms_precise(10);

    /* First 8 bytes only: enough for bMaxPacketSize0, which a full or low
       speed device may differ on from our 8-byte guess. */
    if (ctrl(d, 0x80, 6, 0x0100, 0, 8, 1) != 0)
    {
        return -1;
    }
    uint32_t real_mps = xfer_buf[7];
    if (d->speed != SPEED_SUPER && real_mps != mps && real_mps >= 8)
    {
        zero_ctx(d->in_ctx, 33u * ctx_size);
        ictl = ctx(d->in_ctx, 0);
        ictl[1] = 0x2;                              /* EP0 only */
        fill_slot(d, ctx(d->in_ctx, 1), 1);
        fill_ep0(d, ctx(d->in_ctx, 2), real_mps);
        if (send_cmd((uint32_t)phys(d->in_ctx), (uint32_t)(phys(d->in_ctx) >> 32),
                     TRB_TYPE(TRB_EVALUATE_CTX) | TRB_SLOT(d->slot), &code, &slot) != 0 ||
            code != CC_SUCCESS)
        {
            say("USB: could not update the control packet size");
            return -1;
        }
    }
    return 0;
}

static int configure_cmd(udev_t *d)
{
    uint8_t code, slot;
    if (send_cmd((uint32_t)phys(d->in_ctx), (uint32_t)(phys(d->in_ctx) >> 32),
                 TRB_TYPE(TRB_CONFIGURE_EP) | TRB_SLOT(d->slot), &code, &slot) != 0)
    {
        return -1;
    }
    if (code != CC_SUCCESS)
    {
        say_hex("USB: configure endpoint failed, code ", code);
        return -1;
    }
    return 0;
}

/* ---- HID keyboard ---- */

static void kbd_queue(void)
{
    xhci_ring_push(&kbd.ring, (uint32_t)phys(kbd.report), (uint32_t)(phys(kbd.report) >> 32),
                   8, TRB_TYPE(TRB_NORMAL) | TRB_IOC);
    mmio_barrier();
    w32(db_base + 4u * kbd.slot, kbd.dci);
}

static void feed_event(const hid_event_t *ev)
{
    if (ev->kind == HID_EV_CHAR)
    {
        /* Printable characters, Enter, Backspace and Ctrl+C only, as on the
           serial port: Esc, Tab and other Ctrl combinations are not for
           the shell. */
        int c = ev->value;
        if ((c >= 0x20 && c < 0x7F) || c == '\n' || c == '\b' || c == 0x03)
        {
            keyboard_feed_char((char)c);
        }
    }
    else
    {
        keyboard_feed_key(ev->value);
    }
}

static void kbd_event(uint32_t code)
{
    if (code == CC_SUCCESS || code == CC_SHORT_PACKET)
    {
        hid_event_t evs[HID_MAX_EVENTS];
        int n = hid_report(&hid, kbd.report, evs);
        for (int i = 0; i < n; i++)
        {
            feed_event(&evs[i]);
        }
        if (n > 0)
        {
            rep_usage = evs[n - 1].usage;
            rep_event = evs[n - 1];
            rep_deadline = pit_ticks() + 50;        /* 0.5 s before repeating */
        }
    }
    else if (!kbd.reported_error)
    {
        kbd.reported_error = 1;
        say_hex("USB: keyboard transfer error, code ", code);
    }
    kbd_queue();
}

static int setup_keyboard(udev_t *d)
{
    /* Read the whole configuration: header first for its length. */
    if (ctrl(d, 0x80, 6, 0x0200, 0, 9, 1) != 0)
    {
        return -1;
    }
    uint32_t total = xfer_buf[2] | (xfer_buf[3] << 8);
    uint8_t cfg_value = xfer_buf[5];
    if (total > 255)
    {
        total = 255;
    }
    if (total < 9 || ctrl(d, 0x80, 6, 0x0200, 0, (uint16_t)total, 1) != 0)
    {
        return -1;
    }

    int in_kbd_iface = 0, found = 0;
    uint8_t iface = 0, ep_addr = 0, interval = 10;
    uint16_t ep_mps = 8;
    for (uint32_t off = 0; off + 2 <= total && xfer_buf[off] >= 2; off += xfer_buf[off])
    {
        uint8_t type = xfer_buf[off + 1];
        if (type == 4 && off + 9 <= total)
        {
            in_kbd_iface = (xfer_buf[off + 5] == 3 && xfer_buf[off + 6] == 1 && xfer_buf[off + 7] == 1);
            uint32_t id = ((uint32_t)xfer_buf[off + 5] << 16) | ((uint32_t)xfer_buf[off + 6] << 8) | xfer_buf[off + 7];
            say_hex("USB:   interface class/sub/proto ", id);
            if (in_kbd_iface)
            {
                iface = xfer_buf[off + 2];
            }
        }
        else if (type == 5 && in_kbd_iface && off + 7 <= total && !found &&
                 (xfer_buf[off + 2] & 0x80) && (xfer_buf[off + 3] & 3) == 3)
        {
            ep_addr = xfer_buf[off + 2];
            ep_mps = (uint16_t)(xfer_buf[off + 4] | (xfer_buf[off + 5] << 8));
            interval = xfer_buf[off + 6];
            found = 1;
        }
    }
    if (!found)
    {
        return -1;
    }
    say("USB: found a boot-protocol keyboard");

    if (ctrl(d, 0x00, 9, cfg_value, 0, 0, 0) != 0 ||                /* SET_CONFIGURATION */
        ctrl(d, 0x21, 0x0B, 0, iface, 0, 0) != 0)                   /* SET_PROTOCOL: boot */
    {
        say("USB: could not configure the keyboard");
        return -1;
    }

    uint32_t dci = xhci_dci(ep_addr);
    void *ring = dma_alloc(RING_TRBS * sizeof(xhci_trb_t), 1024);
    kbd.report = dma_alloc(64, 64);
    if (!ring || !kbd.report)
    {
        say("USB: out of DMA memory");
        return -1;
    }
    xhci_ring_init(&kbd.ring, ring, phys(ring), RING_TRBS);

    zero_ctx(d->in_ctx, 33u * ctx_size);
    uint32_t *ictl = ctx(d->in_ctx, 0);
    ictl[1] = 1u | (1u << dci);                     /* slot context + this endpoint */
    fill_slot(d, ctx(d->in_ctx, 1), dci);
    uint32_t *ep = ctx(d->in_ctx, dci + 1);
    ep[0] = xhci_interrupt_interval(d->speed, interval) << 16;
    ep[1] = xhci_ep_dw1(3, EP_TYPE_INTERRUPT_IN, ep_mps);
    ep[2] = (uint32_t)(kbd.ring.phys | 1u);
    ep[3] = (uint32_t)(kbd.ring.phys >> 32);
    ep[4] = xhci_ep_dw4(8, 8);
    if (configure_cmd(d) != 0)
    {
        return -1;
    }

    kbd.slot = d->slot;
    kbd.dci = (uint8_t)dci;
    kbd.active = 1;
    kbd_queue();
    return 0;
}

/* ---- hubs ---- */

static int add_device(udev_t *d);

static void hub_port(udev_t *hub, uint8_t port)
{
    if (ctrl(hub, 0xA3, 0, 0, port, 4, 1) != 0)
    {
        return;
    }
    uint32_t status = xfer_buf[0] | (xfer_buf[1] << 8);
    if (!(status & 1))
    {
        return;                                     /* nothing connected */
    }
    say_hex("USB: hub port connected, port ", port);
    (void)ctrl(hub, 0x23, 1, 16, port, 0, 0);       /* clear connection change */
    if (ctrl(hub, 0x23, 3, 4, port, 0, 0) != 0)     /* PORT_RESET */
    {
        return;
    }
    uint32_t change = 0;
    for (int i = 0; i < 50; i++)
    {
        delay_ms_precise(10);
        if (ctrl(hub, 0xA3, 0, 0, port, 4, 1) != 0)
        {
            return;
        }
        status = xfer_buf[0] | (xfer_buf[1] << 8);
        change = xfer_buf[2] | (xfer_buf[3] << 8);
        if (change & (1u << 4))
        {
            break;
        }
    }
    (void)ctrl(hub, 0x23, 1, 20, port, 0, 0);       /* clear reset change */
    if (!(change & (1u << 4)) || !(status & 2))
    {
        say_hex("USB: hub port did not enable, status ", status);
        return;
    }
    delay_ms_precise(20);

    if (ndevs >= MAX_DEVS)
    {
        say("USB: too many devices");
        return;
    }
    udev_t *c = &devs[ndevs++];
    c->root_port = hub->root_port;
    c->depth = (uint8_t)(hub->depth + 1);
    c->route = hub->route | ((uint32_t)port << (4 * hub->depth));
    c->parent_slot = hub->slot;
    c->parent_port = port;
    c->speed = (status & (1u << 10)) ? SPEED_HIGH : (status & (1u << 9)) ? SPEED_LOW : SPEED_FULL;
    add_device(c);
}

static void setup_hub(udev_t *d)
{
    if (d->depth >= 3)
    {
        return;
    }
    if (ctrl(d, 0x80, 6, 0x0200, 0, 9, 1) != 0)
    {
        return;
    }
    uint8_t cfg_value = xfer_buf[5];
    if (ctrl(d, 0x00, 9, cfg_value, 0, 0, 0) != 0)
    {
        return;
    }
    if (ctrl(d, 0xA0, 6, 0x2900, 0, 9, 1) != 0)     /* hub descriptor */
    {
        return;
    }
    uint8_t nports = xfer_buf[2];
    uint32_t power_wait_ms = (uint32_t)xfer_buf[5] * 2u;
    if (nports == 0 || nports > 15)
    {
        say("USB: odd hub descriptor");
        return;
    }
    say_hex("USB: hub with ports: ", nports);
    d->is_hub = 1;
    d->nports = nports;

    zero_ctx(d->in_ctx, 33u * ctx_size);
    ctx(d->in_ctx, 0)[1] = 1;                       /* update slot context only */
    fill_slot(d, ctx(d->in_ctx, 1), 1);
    if (configure_cmd(d) != 0)
    {
        return;
    }

    for (uint8_t p = 1; p <= nports; p++)
    {
        (void)ctrl(d, 0x23, 3, 8, p, 0, 0);         /* PORT_POWER */
    }
    delay_ms_precise(power_wait_ms + 150);
    for (uint8_t p = 1; p <= nports && !kbd.active; p++)
    {
        hub_port(d, p);
    }
}

static int add_device(udev_t *d)
{
    if (enumerate(d) != 0)
    {
        return -1;
    }
    if (ctrl(d, 0x80, 6, 0x0100, 0, 18, 1) != 0)
    {
        return -1;
    }
    uint32_t vidpid = xfer_buf[8] | (xfer_buf[9] << 8) | ((uint32_t)xfer_buf[10] << 16) | ((uint32_t)xfer_buf[11] << 24);
    uint8_t cls = xfer_buf[4];
    say_hex("USB: device vid/pid (pid high) ", vidpid);
    if (cls == 9)
    {
        setup_hub(d);
    }
    else if (!kbd.active)
    {
        (void)setup_keyboard(d);
    }
    return 0;
}

/* ---- controller ---- */

static int wait_status(uint32_t mask, uint32_t want, uint32_t timeout_ms)
{
    for (uint32_t i = 0; i < timeout_ms; i++)
    {
        if ((r32(op_base + OP_USBSTS) & mask) == want)
        {
            return 0;
        }
        delay_ms_precise(1);
    }
    return -1;
}

static void find_usb2_ports(void)
{
    uint32_t hcc = r32(cap_base + CAP_HCCPARAMS1);
    uint32_t off = (hcc >> 16) & 0xFFFFu;
    uintptr_t p = cap_base + ((uintptr_t)off << 2);
    for (int guard = 0; off && guard < 32; guard++)
    {
        uint32_t dw0 = r32(p);
        if ((dw0 & 0xFF) == 2)                       /* supported protocol */
        {
            uint32_t major = dw0 >> 24;
            uint32_t dw2 = r32(p + 8);
            uint32_t first = dw2 & 0xFF, count = (dw2 >> 8) & 0xFF;
            if (major == 2)
            {
                for (uint32_t i = 0; i < count && first + i < 64; i++)
                {
                    port_is_usb2[first + i] = 1;
                }
            }
        }
        uint32_t next = (dw0 >> 8) & 0xFF;
        if (!next)
        {
            break;
        }
        p += (uintptr_t)next << 2;
    }
}

int usb_init(uint64_t xhci_base, void (*say_fn)(const char *))
{
    say = say_fn;
    cap_base = (uintptr_t)xhci_base;

    /* The VL805 may still be loading its firmware: its registers read as all
       ones until it is up. */
    uint32_t dw0 = 0xFFFFFFFFu;
    for (int i = 0; i < 200; i++)
    {
        dw0 = r32(cap_base);
        if (dw0 != 0xFFFFFFFFu && dw0 != 0)
        {
            break;
        }
        delay_ms_precise(10);
    }
    if (dw0 == 0xFFFFFFFFu || dw0 == 0)
    {
        say("USB: xHCI registers do not respond");
        return 0;
    }
    uint32_t caplen = dw0 & 0xFF;
    say_hex("USB: xHCI version ", dw0 >> 16);
    op_base = cap_base + caplen;
    uint32_t hcs1 = r32(cap_base + CAP_HCSPARAMS1);
    uint32_t hcs2 = r32(cap_base + CAP_HCSPARAMS2);
    uint32_t hcc1 = r32(cap_base + CAP_HCCPARAMS1);
    db_base = cap_base + (r32(cap_base + CAP_DBOFF) & ~3u);
    rt_base = cap_base + (r32(cap_base + CAP_RTSOFF) & ~0x1Fu);
    max_slots = hcs1 & 0xFF;
    max_ports = hcs1 >> 24;
    ctx_size = (hcc1 & (1u << 2)) ? 64 : 32;
    if (max_slots > MAX_DEVS)
    {
        max_slots = MAX_DEVS;
    }
    if (max_ports > 63)
    {
        max_ports = 63;
    }
    say_hex("USB: root ports ", max_ports);
    say_hex("USB: context size ", ctx_size);

    /* Stop, then reset. */
    if (!(r32(op_base + OP_USBSTS) & STS_HCH))
    {
        w32(op_base + OP_USBCMD, r32(op_base + OP_USBCMD) & ~CMD_RS);
        if (wait_status(STS_HCH, STS_HCH, 100) != 0)
        {
            say("USB: controller will not halt");
            return 0;
        }
    }
    w32(op_base + OP_USBCMD, CMD_HCRST);
    for (int i = 0; i < 500 && (r32(op_base + OP_USBCMD) & CMD_HCRST); i++)
    {
        delay_ms_precise(1);
    }
    if (wait_status(STS_CNR, 0, 500) != 0 || (r32(op_base + OP_USBCMD) & CMD_HCRST))
    {
        say("USB: controller reset did not finish");
        return 0;
    }
    say("USB: controller reset");

    w32(op_base + OP_CONFIG, max_slots);
    dcbaa = dma_alloc((max_slots + 1u) * 8u, 64);
    xfer_buf = dma_alloc(XFER_BUF_SIZE, 64);
    xhci_trb_t *cmd_trbs = dma_alloc(RING_TRBS * sizeof(xhci_trb_t), 1024);
    xhci_trb_t *ev_trbs = dma_alloc(RING_TRBS * sizeof(xhci_trb_t), 1024);
    uint32_t *erst = dma_alloc(16, 64);
    if (!dcbaa || !xfer_buf || !cmd_trbs || !ev_trbs || !erst)
    {
        say("USB: out of DMA memory");
        return 0;
    }

    /* Scratchpad buffers the controller wants for itself. */
    uint32_t spad = (((hcs2 >> 21) & 0x1Fu) << 5) | ((hcs2 >> 27) & 0x1Fu);
    if (spad)
    {
        uint64_t *list = dma_alloc(spad * 8u, 64);
        if (!list)
        {
            say("USB: out of DMA memory");
            return 0;
        }
        for (uint32_t i = 0; i < spad; i++)
        {
            void *page = dma_alloc(4096, 4096);
            if (!page)
            {
                say("USB: out of DMA memory");
                return 0;
            }
            list[i] = phys(page);
        }
        dcbaa[0] = phys(list);
    }
    w64(op_base + OP_DCBAAP, phys(dcbaa));

    xhci_ring_init(&cmd_ring, cmd_trbs, phys(cmd_trbs), RING_TRBS);
    w64(op_base + OP_CRCR, phys(cmd_trbs) | 1u);    /* ring cycle state 1 */

    xhci_evring_init(&ev_ring, ev_trbs, phys(ev_trbs), RING_TRBS);
    erst[0] = (uint32_t)phys(ev_trbs);
    erst[1] = (uint32_t)(phys(ev_trbs) >> 32);
    erst[2] = RING_TRBS;
    erst[3] = 0;
    w32(rt_base + RT_ERSTSZ, 1);
    w64(rt_base + RT_ERDP, phys(ev_trbs));
    w64(rt_base + RT_ERSTBA, phys(erst));           /* last: this arms the ring */

    mmio_barrier();
    w32(op_base + OP_USBCMD, CMD_RS);
    if (wait_status(STS_HCH, 0, 100) != 0)
    {
        say("USB: controller will not start");
        return 0;
    }
    say("USB: controller running");

    find_usb2_ports();

    /* Devices take a moment to be seen after the controller starts. */
    int have = 0;
    for (int i = 0; i < 100 && !have; i++)
    {
        for (uint32_t p = 1; p <= max_ports; p++)
        {
            if (port_is_usb2[p] && (r32(op_base + OP_PORTSC(p)) & PORTSC_CCS))
            {
                have = 1;
            }
        }
        if (!have)
        {
            delay_ms_precise(10);
        }
    }
    if (!have)
    {
        say("USB: nothing connected to a USB 2 port");
        return 0;
    }

    for (uint32_t p = 1; p <= max_ports && !kbd.active; p++)
    {
        if (!port_is_usb2[p])
        {
            continue;
        }
        uintptr_t reg = op_base + OP_PORTSC(p);
        uint32_t sc = r32(reg);
        if (!(sc & PORTSC_CCS))
        {
            continue;
        }
        say_hex("USB: device on root port ", p);
        w32(reg, xhci_portsc_write(sc, PORTSC_PR));
        for (int i = 0; i < 100; i++)
        {
            delay_ms_precise(5);
            sc = r32(reg);
            if (sc & PORTSC_PRC)
            {
                break;
            }
        }
        w32(reg, xhci_portsc_write(sc, PORTSC_PRC));  /* acknowledge */
        sc = r32(reg);
        if (!(sc & PORTSC_PED))
        {
            say_hex("USB: root port did not enable, status ", sc);
            continue;
        }
        delay_ms_precise(20);

        if (ndevs >= MAX_DEVS)
        {
            break;
        }
        udev_t *d = &devs[ndevs++];
        d->root_port = (uint8_t)p;
        d->route = 0;
        d->depth = 0;
        d->speed = (uint8_t)PORTSC_SPEED(sc);
        add_device(d);
    }

    if (kbd.active)
    {
        say("USB: keyboard ready, type now");
        return 1;
    }
    say("USB: no keyboard found");
    return 0;
}

void usb_poll(void)
{
    if (!kbd.active)
    {
        return;
    }
    xhci_trb_t t;
    while (next_event(&t))
    {
        other_event(&t);
    }

    /* Key repeat: while the last pressed key is still down. */
    if (rep_usage)
    {
        int held = 0;
        for (int i = 2; i < 8; i++)
        {
            if (hid.prev[i] == rep_usage)
            {
                held = 1;
            }
        }
        if (!held)
        {
            rep_usage = 0;
        }
        else if ((int32_t)(pit_ticks() - rep_deadline) >= 0)
        {
            feed_event(&rep_event);
            rep_deadline = pit_ticks() + 3;          /* about 33 per second */
        }
    }
}