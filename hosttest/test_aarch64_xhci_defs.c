/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Checks the xHCI ring and bit-packing logic in
   kernel/arch/aarch64/xhci_defs.h, #included directly. The controller gives
   no error for a malformed ring or context: it just never completes the
   command. Expected values are worked out by hand from the xHCI spec (TRB
   type in bits 15:10, cycle bit 0, slot context route string 19:0, speed
   23:20, hub 26, context entries 31:27, and so on) and written as literals. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/arch/aarch64/xhci_defs.h"

static int failures = 0;

static void check(const char *name, int condition)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition)
    {
        failures++;
    }
}

int main(void)
{
    /* ---- producer ring ---- */
    xhci_trb_t mem[8];
    xhci_ring_t r;
    xhci_ring_init(&r, mem, 0x1000, 8);   /* 7 usable entries + 1 link */

    check("link TRB at the end points back to the ring start",
          mem[7].p0 == 0x1000 && mem[7].p1 == 0);
    check("link TRB is type 6 with toggle-cycle set",
          (mem[7].control >> 10 & 0x3F) == 6 && (mem[7].control & TRB_LINK_TC));
    check("producer starts at cycle 1", r.cycle == 1 && r.enq == 0);

    uint64_t a0 = xhci_ring_push(&r, 0xAAAA, 0xBBBB, 0xCCCC, TRB_TYPE(TRB_NORMAL));
    check("push returns the TRB's physical address", a0 == 0x1000);
    check("first TRB carries cycle bit 1", (mem[0].control & 1) == 1 && mem[0].p0 == 0xAAAA);
    check("type field is kept", (mem[0].control >> 10 & 0x3F) == TRB_NORMAL);
    check("a caller-supplied cycle bit is overridden", (xhci_ring_push(&r, 0, 0, 0, 0xFFFFFFFFu), (mem[1].control & 1) == 1));

    for (int i = 0; i < 4; i++)
    {
        xhci_ring_push(&r, 0, 0, 0, 0);          /* fills entries 2..5 */
    }
    check("5 pushes after the first two leave one usable entry", r.enq == 6 && r.cycle == 1);
    uint64_t a6 = xhci_ring_push(&r, 1, 2, 3, TRB_TYPE(TRB_NORMAL));   /* entry 6, the last usable one */
    check("last usable entry address", a6 == 0x1000 + 6 * 16);
    check("reaching the link wraps the producer to 0 and flips the cycle",
          r.enq == 0 && r.cycle == 0);
    check("the link TRB took the OLD cycle bit so the controller follows it",
          (mem[7].control & 1) == 1);
    xhci_ring_push(&r, 9, 9, 9, TRB_TYPE(TRB_NORMAL));
    check("after the wrap new TRBs carry cycle 0 at entry 0",
          (mem[0].control & 1) == 0 && mem[0].p0 == 9);

    /* ---- event ring ---- */
    xhci_trb_t ev[4];
    xhci_evring_t e;
    xhci_evring_init(&e, ev, 0x2000, 4);
    xhci_trb_t got;
    check("an empty event ring yields nothing", xhci_evring_pop(&e, &got) == 0);

    ev[0].p0 = 11; ev[0].control = TRB_TYPE(TRB_EV_CMD_DONE) | 1;      /* cycle 1: new */
    check("an event with the expected cycle is taken", xhci_evring_pop(&e, &got) == 1 && got.p0 == 11);
    check("the next slot is still empty", xhci_evring_pop(&e, &got) == 0);
    check("dequeue address advances 16 bytes per event", xhci_evring_deq_phys(&e) == 0x2010);

    ev[1].control = 1; ev[2].control = 1; ev[3].control = 1;
    int taken = 0;
    while (taken < 10 && xhci_evring_pop(&e, &got))   /* bounded: a broken ring would never run dry */
    {
        taken++;
    }
    check("three more events consumed", taken == 3);
    check("wrap flips the consumer cycle state and returns to entry 0", e.deq == 0 && e.ccs == 0);
    check("old events (cycle 1) are stale after the wrap", xhci_evring_pop(&e, &got) == 0);
    ev[0].control = 0;   /* controller rewrites entry 0 with cycle 0 */
    ev[0].p0 = 77;
    check("a fresh event with the flipped cycle is accepted", xhci_evring_pop(&e, &got) == 1 && got.p0 == 77);

    /* ---- control transfer TRBs ---- */
    check("GET_DESCRIPTOR(device) setup packet word 0",
          XHCI_SETUP_P0(0x80, 6, 0x0100) == 0x01000680u);
    check("setup packet word 1: wIndex 0, wLength 18",
          XHCI_SETUP_P1(0, 18) == 0x00120000u);
    check("setup stage control: type 2, IDT, IN data stage",
          xhci_setup_control(TRT_IN) == 0x00030840u);
    check("setup stage control with no data stage has TRT 0",
          xhci_setup_control(TRT_NONE) == 0x00000840u);
    check("status stage after an IN data stage is OUT (no DIR bit), with IOC",
          xhci_status_control(1, 1) == 0x00001020u);
    check("status stage with no data stage is IN",
          xhci_status_control(0, 0) == 0x00011020u);
    check("status stage after an OUT data stage is IN",
          xhci_status_control(0, 1) == 0x00011020u);

    /* ---- contexts ---- */
    check("slot dw0: route 0x3, high speed, no hub, 1 entry",
          xhci_slot_dw0(3, SPEED_HIGH, 0, 1) == 0x08300003u);
    check("slot dw0: hub bit and 1 entry, full speed",
          xhci_slot_dw0(0, SPEED_FULL, 1, 1) == 0x0C100000u);
    check("slot dw0 route string is limited to 20 bits",
          (xhci_slot_dw0(0xFFFFFFFFu, 0, 0, 0) & 0x07FFFFFFu) == 0x000FFFFFu);
    check("slot dw1: root port 2, 4-port hub", xhci_slot_dw1(2, 4) == 0x04020000u);
    check("slot dw2: TT hub slot 5, TT port 3", xhci_slot_dw2(5, 3) == 0x00000305u);
    check("EP dw1: control endpoint, CErr 3, max packet 64",
          xhci_ep_dw1(3, EP_TYPE_CONTROL, 64) == 0x00400026u);
    check("EP dw1: interrupt IN, CErr 3, max packet 8",
          xhci_ep_dw1(3, EP_TYPE_INTERRUPT_IN, 8) == 0x0008003Eu);
    check("EP dw4: average TRB length 8, max ESIT payload 8", xhci_ep_dw4(8, 8) == 0x00080008u);

    check("DCI of the control endpoint is 1", xhci_dci(0x00) == 0);
    check("DCI of endpoint 1 IN is 3", xhci_dci(0x81) == 3);
    check("DCI of endpoint 1 OUT is 2", xhci_dci(0x01) == 2);
    check("DCI of endpoint 2 IN is 5", xhci_dci(0x82) == 5);

    check("initial control max packet size by speed",
          xhci_ep0_mps(SPEED_LOW) == 8 && xhci_ep0_mps(SPEED_FULL) == 8 &&
          xhci_ep0_mps(SPEED_HIGH) == 64 && xhci_ep0_mps(SPEED_SUPER) == 512);

    check("interrupt interval, full speed 10 ms -> 2^6 x 125 us = 8 ms",
          xhci_interrupt_interval(SPEED_FULL, 10) == 6);
    check("interrupt interval, low speed 8 ms -> 6", xhci_interrupt_interval(SPEED_LOW, 8) == 6);
    check("interrupt interval, 1 ms -> 3 (the smallest full speed value)", xhci_interrupt_interval(SPEED_FULL, 1) == 3);
    check("interrupt interval, 255 ms -> clamp down to 10", xhci_interrupt_interval(SPEED_FULL, 255) == 10);
    check("interrupt interval, high speed bInterval 4 -> 3", xhci_interrupt_interval(SPEED_HIGH, 4) == 3);
    check("interrupt interval, bInterval 0 is treated as 1",
          xhci_interrupt_interval(SPEED_FULL, 0) == 3 && xhci_interrupt_interval(SPEED_HIGH, 0) == 0);

    /* ---- PORTSC ---- */
    uint32_t portsc = PORTSC_CCS | PORTSC_PED | PORTSC_PP | (1u << 17) | (1u << 21) | (3u << 10);
    uint32_t w = xhci_portsc_write(portsc, PORTSC_PR);
    check("writing back PORTSC never re-sets the enable bit or any change bit",
          !(w & PORTSC_PED) && !(w & PORTSC_W1C_MASK));
    check("it keeps the power bit and speed, and adds the reset request",
          (w & PORTSC_PP) && (w & PORTSC_PR) && PORTSC_SPEED(w) == 3);
    check("acknowledging a change bit means passing it in",
          (xhci_portsc_write(portsc, PORTSC_PRC) & PORTSC_PRC) != 0);
    check("speed field decodes bits 13:10", PORTSC_SPEED(0x00001400u) == 5 && PORTSC_SPEED(0x00000C00u) == 3);

    return failures;
}