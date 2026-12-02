/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef XHCI_DEFS_H
#define XHCI_DEFS_H

#include <stdint.h>

/* xHCI data structures and the bit-packing around them, kept free of any
   hardware access so hosttest/test_aarch64_xhci_defs.c includes this header.
   A mistake in any of these does not fail loudly: the controller simply
   ignores the command, or follows a ring into the weeds, and the symptom is
   a USB device that never appears. */

/* TRB types (control word bits 15:10). */
#define TRB_NORMAL          1u
#define TRB_SETUP           2u
#define TRB_DATA            3u
#define TRB_STATUS          4u
#define TRB_LINK            6u
#define TRB_ENABLE_SLOT     9u
#define TRB_ADDRESS_DEVICE  11u
#define TRB_CONFIGURE_EP    12u
#define TRB_EVALUATE_CTX    13u
#define TRB_EV_TRANSFER     32u
#define TRB_EV_CMD_DONE     33u
#define TRB_EV_PORT_CHANGE  34u

#define TRB_CYCLE   (1u << 0)
#define TRB_LINK_TC (1u << 1)   /* toggle cycle at this link */
#define TRB_IOC     (1u << 5)   /* interrupt on completion: raise an event */
#define TRB_IDT     (1u << 6)   /* immediate data: setup packet is in the TRB */
#define TRB_DIR_IN  (1u << 16)

#define TRB_TYPE(t)       ((uint32_t)(t) << 10)
#define TRB_SLOT(s)       ((uint32_t)(s) << 24)
#define TRB_EVENT_TYPE(c) (((c) >> 10) & 0x3Fu)
#define TRB_EVENT_CODE(st) (((st) >> 24) & 0xFFu)
#define TRB_EVENT_SLOT(c) (((c) >> 24) & 0xFFu)
#define TRB_EVENT_EP(c)   (((c) >> 16) & 0x1Fu)

#define CC_SUCCESS      1u
#define CC_SHORT_PACKET 13u

/* Setup stage transfer type (control word bits 17:16). */
#define TRT_NONE 0u
#define TRT_OUT  2u
#define TRT_IN   3u

typedef struct
{
    uint32_t p0;       /* parameter, low */
    uint32_t p1;       /* parameter, high */
    uint32_t status;
    uint32_t control;
} xhci_trb_t;

/* ---- producer ring (command ring and every transfer ring) ---- */

typedef struct
{
    xhci_trb_t *trbs;
    uint32_t size;     /* entries including the final link TRB */
    uint32_t enq;      /* next slot to write */
    uint32_t cycle;    /* producer cycle state, 0 or 1 */
    uint64_t phys;
} xhci_ring_t;

static inline void xhci_ring_init(xhci_ring_t *r, xhci_trb_t *trbs, uint64_t phys, uint32_t size)
{
    for (uint32_t i = 0; i < size; i++)
    {
        trbs[i].p0 = trbs[i].p1 = trbs[i].status = trbs[i].control = 0;
    }
    r->trbs = trbs;
    r->size = size;
    r->enq = 0;
    r->cycle = 1;
    r->phys = phys;
    /* The last entry links back to the start and flips the cycle state. Its
       own cycle bit is written when the producer reaches it. */
    xhci_trb_t *link = &trbs[size - 1];
    link->p0 = (uint32_t)phys;
    link->p1 = (uint32_t)(phys >> 32);
    link->control = TRB_TYPE(TRB_LINK) | TRB_LINK_TC;
}

/* Appends one TRB and returns its physical address (a command or transfer
   event refers back to it by that address). The cycle bit is added here. */
static inline uint64_t xhci_ring_push(xhci_ring_t *r, uint32_t p0, uint32_t p1,
                                      uint32_t status, uint32_t control)
{
    xhci_trb_t *t = &r->trbs[r->enq];
    uint64_t addr = r->phys + (uint64_t)r->enq * sizeof(xhci_trb_t);
    t->p0 = p0;
    t->p1 = p1;
    t->status = status;
    t->control = (control & ~TRB_CYCLE) | r->cycle;
    r->enq++;
    if (r->enq == r->size - 1)
    {
        xhci_trb_t *link = &r->trbs[r->size - 1];
        link->control = (link->control & ~TRB_CYCLE) | r->cycle;
        r->enq = 0;
        r->cycle ^= 1u;
    }
    return addr;
}

/* ---- consumer ring (the event ring) ---- */

typedef struct
{
    xhci_trb_t *trbs;
    uint32_t size;
    uint32_t deq;
    uint32_t ccs;      /* consumer cycle state: the cycle value that means "new" */
    uint64_t phys;
} xhci_evring_t;

static inline void xhci_evring_init(xhci_evring_t *e, xhci_trb_t *trbs, uint64_t phys, uint32_t size)
{
    for (uint32_t i = 0; i < size; i++)
    {
        trbs[i].p0 = trbs[i].p1 = trbs[i].status = trbs[i].control = 0;
    }
    e->trbs = trbs;
    e->size = size;
    e->deq = 0;
    e->ccs = 1;
    e->phys = phys;
}

/* Takes the next event if the controller has written one (its cycle bit
   matches ours). Returns 1 and fills *out, or 0 if the ring is empty. */
static inline int xhci_evring_pop(xhci_evring_t *e, xhci_trb_t *out)
{
    /* volatile: the controller writes these entries behind the compiler's back */
    volatile xhci_trb_t *t = &e->trbs[e->deq];
    uint32_t control = t->control;
    if ((control & TRB_CYCLE) != e->ccs)
    {
        return 0;
    }
    out->p0 = t->p0;
    out->p1 = t->p1;
    out->status = t->status;
    out->control = control;
    e->deq++;
    if (e->deq == e->size)
    {
        e->deq = 0;
        e->ccs ^= 1u;
    }
    return 1;
}

static inline uint64_t xhci_evring_deq_phys(const xhci_evring_t *e)
{
    return e->phys + (uint64_t)e->deq * sizeof(xhci_trb_t);
}

/* ---- control transfers ---- */

#define XHCI_SETUP_P0(bm, req, value) \
    ((uint32_t)(bm) | ((uint32_t)(req) << 8) | ((uint32_t)(value) << 16))
#define XHCI_SETUP_P1(index, length) \
    ((uint32_t)(index) | ((uint32_t)(length) << 16))

static inline uint32_t xhci_setup_control(uint32_t trt)
{
    return TRB_TYPE(TRB_SETUP) | TRB_IDT | (trt << 16);
}

/* The status stage runs opposite to the data stage; with no data stage it is
   IN. */
static inline uint32_t xhci_status_control(int data_in, int has_data)
{
    uint32_t c = TRB_TYPE(TRB_STATUS) | TRB_IOC;
    if (!has_data || !data_in)
    {
        c |= TRB_DIR_IN;
    }
    return c;
}

/* ---- contexts ---- */

/* USB speed IDs as the controller reports them in PORTSC and takes them in
   the slot context. */
#define SPEED_FULL  1u
#define SPEED_LOW   2u
#define SPEED_HIGH  3u
#define SPEED_SUPER 4u

#define EP_TYPE_CONTROL      4u
#define EP_TYPE_INTERRUPT_IN 7u

static inline uint32_t xhci_slot_dw0(uint32_t route, uint32_t speed, uint32_t hub, uint32_t entries)
{
    return (route & 0xFFFFFu) | (speed << 20) | (hub << 26) | (entries << 27);
}

static inline uint32_t xhci_slot_dw1(uint32_t root_port, uint32_t num_ports)
{
    return (root_port << 16) | (num_ports << 24);
}

static inline uint32_t xhci_slot_dw2(uint32_t tt_hub_slot, uint32_t tt_port)
{
    return tt_hub_slot | (tt_port << 8);
}

static inline uint32_t xhci_ep_dw1(uint32_t cerr, uint32_t type, uint32_t max_packet)
{
    return (cerr << 1) | (type << 3) | (max_packet << 16);
}

static inline uint32_t xhci_ep_dw4(uint32_t avg_trb_len, uint32_t max_esit)
{
    return avg_trb_len | (max_esit << 16);
}

/* Device context index of an endpoint: 1 is the default control endpoint,
   then OUT = 2n, IN = 2n + 1 for endpoint number n. */
static inline uint32_t xhci_dci(uint8_t ep_address)
{
    return (uint32_t)(ep_address & 0x0Fu) * 2u + (ep_address >> 7);
}

/* Default control endpoint max packet size before the real one is known. */
static inline uint32_t xhci_ep0_mps(uint32_t speed)
{
    switch (speed)
    {
    case SPEED_HIGH:  return 64;
    case SPEED_SUPER: return 512;
    default:          return 8;
    }
}

/* The interrupt endpoint "interval" field is a power of two in 125 us
   units. A full or low speed device states bInterval in milliseconds, so
   it becomes floor(log2(bInterval * 8)) always between 3 and 10 for a byte-sized bInterval; a high speed one
   already states 2^(bInterval-1) microframes, so it becomes bInterval - 1. */
static inline uint32_t xhci_interrupt_interval(uint32_t speed, uint32_t binterval)
{
    if (speed == SPEED_HIGH || speed == SPEED_SUPER)
    {
        if (binterval < 1)
        {
            binterval = 1;
        }
        if (binterval > 16)
        {
            binterval = 16;
        }
        return binterval - 1;
    }
    uint32_t units = (binterval ? binterval : 1) * 8u;
    uint32_t n = 0;
    while ((units >> (n + 1)) != 0)
    {
        n++;
    }
    /* binterval is a byte (at most 255) so units is at most 2040: n is
       always within 3..10 and needs no clamp. */
    return n;
}

/* ---- PORTSC ---- */

/* Bits of PORTSC that are cleared by writing 1: the port enable bit and the
   seven "change" bits. Writing back a value read from the register with any
   of them set would acknowledge them, or disable the port. */
#define PORTSC_W1C_MASK \
    ((1u << 1) | (1u << 17) | (1u << 18) | (1u << 19) | (1u << 20) | \
     (1u << 21) | (1u << 22) | (1u << 23))
#define PORTSC_CCS (1u << 0)
#define PORTSC_PED (1u << 1)
#define PORTSC_PR  (1u << 4)
#define PORTSC_PP  (1u << 9)
#define PORTSC_PRC (1u << 21)
#define PORTSC_SPEED(v) (((v) >> 10) & 0xFu)

/* Value to write to change `set` while leaving every other bit alone and
   acknowledging nothing. To acknowledge a change, pass it in `set`. */
static inline uint32_t xhci_portsc_write(uint32_t current, uint32_t set)
{
    return (current & ~PORTSC_W1C_MASK) | set;
}

#endif