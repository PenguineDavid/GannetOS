/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* BCM2711 PCIe root complex and VL805 bring-up. The register sequence follows
   U-Boot's drivers/pci/pcie_brcmstb.c and Linux's pcie-brcmstb.c, trimmed to
   the one fixed topology a Pi 4 has (root port on bus 0, VL805 on bus 1) and
   with every wait bounded. */

#include "kernel/arch/aarch64/pcie.h"
#include "kernel/arch/aarch64/board.h"
#include "kernel/arch/aarch64/mbox.h"
#include "kernel/arch/aarch64/exc_guard.h"
#include "asm/mmio.h"
#include "kernel/arch/aarch64/dbg_stage.h"

#if defined(BOARD_RPI4)

#define PCIE_BASE 0xFD500000UL

/* Where the root complex shows PCI memory space to the CPU: PCI address
   0xC0000000 and up appears at CPU 0x6_0000_0000, 1 GiB of it (the
   "ranges" of the pcie node in bcm2711.dtsi). mmu.c maps this range. */
#define PCI_MEM_BUS_BASE  0xC0000000ULL
#define PCI_MEM_CPU_BASE  0x600000000ULL
#define PCI_MEM_SIZE      0x40000000ULL

/* Controller registers (offsets from PCIE_BASE). */
#define RC_CFG_VENDOR_SPECIFIC_REG1   0x0188u
#define RC_CFG_PRIV1_ID_VAL3          0x043Cu
#define RC_CFG_PRIV1_LINK_CAPABILITY  0x04DCu
#define MISC_MISC_CTRL                0x4008u
#define MISC_CPU_2_PCIE_MEM_WIN0_LO   0x400Cu
#define MISC_CPU_2_PCIE_MEM_WIN0_HI   0x4010u
#define MISC_RC_BAR1_CONFIG_LO        0x402Cu
#define MISC_RC_BAR2_CONFIG_LO        0x4034u
#define MISC_RC_BAR2_CONFIG_HI        0x4038u
#define MISC_RC_BAR3_CONFIG_LO        0x403Cu
#define MISC_PCIE_STATUS              0x4068u
#define MISC_WIN0_BASE_LIMIT          0x4070u
#define MISC_WIN0_BASE_HI             0x4080u
#define MISC_WIN0_LIMIT_HI            0x4084u
#define MISC_HARD_DEBUG               0x4204u
#define MSI_INTR2_CLR                 0x4508u
#define MSI_INTR2_MASK_SET            0x4510u
#define EXT_CFG_DATA                  0x8000u
#define EXT_CFG_INDEX                 0x9000u
#define RGR1_SW_INIT_1                0x9210u

#define RGR1_SW_INIT_1_PERST          0x1u
#define RGR1_SW_INIT_1_INIT           0x2u
#define HARD_DEBUG_SERDES_IDDQ        0x08000000u
#define MISC_CTRL_SCB_ACCESS_EN       0x00001000u
#define MISC_CTRL_CFG_READ_UR_MODE    0x00002000u
#define MISC_CTRL_RCB_MPS_MODE        0x00000400u
#define MISC_CTRL_MAX_BURST_MASK      0x00300000u   /* 0 in this field = 128 bytes */
#define MISC_CTRL_SCB0_SIZE_MASK      0xF8000000u
#define MISC_CTRL_SCB0_SIZE_SHIFT     27
#define RC_BAR_SIZE_MASK              0x1Fu
#define STATUS_PORT_MASK              0x80u         /* 1 = root complex mode */
#define STATUS_DL_ACTIVE              0x20u
#define STATUS_PHYLINKUP              0x10u
#define LINKCAP_ASPM_SUPPORT_MASK     0xC00u

/* What the inbound window exposes to PCI devices: CPU RAM from address 0,
   3 GiB of it (the pcie node's "dma-ranges"), rounded up by the hardware to
   a 4 GiB BAR, whose size code is log2(4 GiB) - 15 = 17. */
#define RC_BAR2_SIZE_CODE 17u

/* The firmware's "notify VL805 reset" property tag; its value is the PCI
   address of the device, bus 1 device 0 function 0. */
#define MBOX_TAG_NOTIFY_XHCI_RESET 0x00030058u
#define VL805_PCI_ADDR             0x00100000u

#define VL805_ID 0x34831106u   /* device 0x3483, vendor 0x1106 */

/* Where in PCI memory space the VL805's BAR is placed. */
#define XHCI_BUS_ADDR 0xC0000000u

static inline uint32_t rd(uint32_t off)            { return mmio_read32(PCIE_BASE + off); }
static inline void wr(uint32_t off, uint32_t val)  { mmio_write32(PCIE_BASE + off, val); }

static uint64_t counter(void)
{
    uint64_t v;
    __asm__ volatile("isb\n mrs %0, cntpct_el0" : "=r"(v) :: "memory");
    return v;
}

static void delay_us(uint32_t us)
{
    uint64_t freq;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
    if (freq == 0)
    {
        freq = 54000000ull;
    }
    uint64_t start = counter();
    uint64_t ticks = freq * us / 1000000ull;
    while (counter() - start < ticks)
    {
    }
}

static void delay_ms(uint32_t ms)
{
    delay_us(ms * 1000u);
}

static int link_up(void)
{
    uint32_t s = rd(MISC_PCIE_STATUS);
    return (s & STATUS_DL_ACTIVE) && (s & STATUS_PHYLINKUP);
}

/* Reads a 32-bit register of the device on bus 1 (the VL805). The index
   register selects bus/device/function; the data window then reads that
   device's config space. */
static uint32_t cfg1_read(uint32_t where)
{
    wr(EXT_CFG_INDEX, VL805_PCI_ADDR);
    return rd(EXT_CFG_DATA + (where & 0xFFC));
}

static void cfg1_write(uint32_t where, uint32_t value)
{
    wr(EXT_CFG_INDEX, VL805_PCI_ADDR);
    wr(EXT_CFG_DATA + (where & 0xFFC), value);
}

static void hex32(char *out, uint32_t v)
{
    out[0] = '0';
    out[1] = 'x';
    for (int i = 0; i < 8; i++)
    {
        out[2 + i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 0xF];
    }
    out[10] = '\0';
}

static void say_value(void (*say)(const char *), const char *label, uint32_t value)
{
    char line[64];
    int n = 0;
    while (label[n] && n < 40)
    {
        line[n] = label[n];
        n++;
    }
    hex32(&line[n], value);
    say(line);
}

static void set_outbound_window(unsigned win, uint64_t phys, uint64_t pci, uint64_t size)
{
    wr(MISC_CPU_2_PCIE_MEM_WIN0_LO + win * 8, (uint32_t)pci);
    wr(MISC_CPU_2_PCIE_MEM_WIN0_HI + win * 8, (uint32_t)(pci >> 32));

    uint64_t base_mb = phys / 0x100000ull;
    uint64_t limit_mb = (phys + size - 1) / 0x100000ull;

    uint32_t t = rd(MISC_WIN0_BASE_LIMIT + win * 4);
    t &= ~(0xFFF0u | 0xFFF00000u);
    t |= (uint32_t)((base_mb << 4) & 0xFFF0u);
    t |= (uint32_t)((limit_mb << 20) & 0xFFF00000u);
    wr(MISC_WIN0_BASE_LIMIT + win * 4, t);

    t = rd(MISC_WIN0_BASE_HI + win * 8);
    t = (t & ~0xFFu) | (uint32_t)((base_mb >> 12) & 0xFFu);
    wr(MISC_WIN0_BASE_HI + win * 8, t);

    t = rd(MISC_WIN0_LIMIT_HI + win * 8);
    t = (t & ~0xFFu) | (uint32_t)((limit_mb >> 12) & 0xFFu);
    wr(MISC_WIN0_LIMIT_HI + win * 8, t);
}

uint64_t pcie_usb_bringup(void (*say)(const char *message))
{
    /* An emulator that does not model the controller aborts on the first
       access; a real Pi answers. Find out without crashing. */
    DBG_STAGE(10);                  /* entered, before touching the controller */
    /* Probe the reset generator register, not a MISC register. On a real
       Pi 400 the first read of MISC_PCIE_STATUS, before the bridge had
       been through the reset sequence below, stalled for seconds and then
       ended in an SError, which this guard cannot catch (it only handles
       synchronous aborts, what an emulator raises). RGR1_SW_INIT_1 is the
       register the reset sequence writes first, as in Linux's
       brcm_pcie_setup(), so it is the best candidate for a first access.
       If the DBG_STAGE report still stops at 10, the whole block is not
       answering (power or clock), not just the MISC registers. */
    exc_guard_begin();
    (void)rd(RGR1_SW_INIT_1);
    if (exc_guard_end())
    {
        say("PCIe: controller not present (an emulator?), no USB");
        return 0;
    }
    DBG_STAGE(11);                  /* the first read of the reset generator */

    say("PCIe: resetting root complex");
    DBG_STAGE(12);

    /* Hold the bridge and the PERST# line asserted, power up the SerDes, then
       release the bridge. */
    wr(RGR1_SW_INIT_1, rd(RGR1_SW_INIT_1) | RGR1_SW_INIT_1_INIT);
    wr(RGR1_SW_INIT_1, rd(RGR1_SW_INIT_1) | RGR1_SW_INIT_1_PERST);
    delay_us(100);
    wr(RGR1_SW_INIT_1, rd(RGR1_SW_INIT_1) & ~RGR1_SW_INIT_1_INIT);
    wr(MISC_HARD_DEBUG, rd(MISC_HARD_DEBUG) & ~HARD_DEBUG_SERDES_IDDQ);
    delay_us(100);
    DBG_STAGE(13);                  /* reset, PERST and SerDes power writes done */

    uint32_t ctrl = rd(MISC_MISC_CTRL);
    ctrl &= ~MISC_CTRL_MAX_BURST_MASK;
    ctrl |= MISC_CTRL_SCB_ACCESS_EN | MISC_CTRL_CFG_READ_UR_MODE | MISC_CTRL_RCB_MPS_MODE;
    ctrl = (ctrl & ~MISC_CTRL_SCB0_SIZE_MASK) | (RC_BAR2_SIZE_CODE << MISC_CTRL_SCB0_SIZE_SHIFT);
    wr(MISC_MISC_CTRL, ctrl);
    DBG_STAGE(14);

    wr(MISC_RC_BAR1_CONFIG_LO, rd(MISC_RC_BAR1_CONFIG_LO) & ~RC_BAR_SIZE_MASK);
    wr(MISC_RC_BAR3_CONFIG_LO, rd(MISC_RC_BAR3_CONFIG_LO) & ~RC_BAR_SIZE_MASK);
    wr(MSI_INTR2_MASK_SET, 0xFFFFFFFFu);
    wr(MSI_INTR2_CLR, 0xFFFFFFFFu);
    DBG_STAGE(15);

    /* Inbound: let the device reach CPU RAM at the same addresses (offset 0). */
    wr(MISC_RC_BAR2_CONFIG_LO, RC_BAR2_SIZE_CODE);
    wr(MISC_RC_BAR2_CONFIG_HI, 0);
    DBG_STAGE(16);

    /* Release PERST# and wait for the link. */
    wr(RGR1_SW_INIT_1, rd(RGR1_SW_INIT_1) & ~RGR1_SW_INIT_1_PERST);
    delay_ms(100);
    int waited = 0;
    while (!link_up() && waited < 100)
    {
        delay_ms(5);
        waited += 5;
    }
    DBG_STAGE(17);                  /* PERST released, link wait over */
    say_value(say, "PCIe: status register ", rd(MISC_PCIE_STATUS));
    if (!link_up())
    {
        say("PCIe: link is DOWN, stopping");
        return 0;
    }
    if (!(rd(MISC_PCIE_STATUS) & STATUS_PORT_MASK))
    {
        say("PCIe: controller is not in root complex mode, stopping");
        return 0;
    }
    say("PCIe: link up");

    set_outbound_window(0, PCI_MEM_CPU_BASE, PCI_MEM_BUS_BASE, PCI_MEM_SIZE);
    DBG_STAGE(18);

    /* Make the root port look like a PCI-to-PCI bridge, little endian, and
       turn off ASPM, as the reference drivers do. */
    uint32_t id3 = rd(RC_CFG_PRIV1_ID_VAL3);
    wr(RC_CFG_PRIV1_ID_VAL3, (id3 & ~0xFFFFFFu) | 0x060400u);
    wr(RC_CFG_VENDOR_SPECIFIC_REG1, rd(RC_CFG_VENDOR_SPECIFIC_REG1) & ~0xCu);
    wr(RC_CFG_PRIV1_LINK_CAPABILITY, rd(RC_CFG_PRIV1_LINK_CAPABILITY) & ~LINKCAP_ASPM_SUPPORT_MASK);
    DBG_STAGE(19);

    /* Bridge (bus 0): secondary and subordinate bus 1, a 1 MiB memory window
       at the bottom of PCI memory space, memory and bus-master enabled.
       Bus 0's config space is the controller's own register block. */
    wr(0x18, 0x00010100u);                                     /* primary 0, secondary 1, subordinate 1 */
    wr(0x20, ((uint32_t)(XHCI_BUS_ADDR >> 16) + 0xF) << 16 | (XHCI_BUS_ADDR >> 16));
    wr(0x04, (rd(0x04) & 0xFFFF0000u) | 0x0006u);
    DBG_STAGE(20);
    say("PCIe: root port configured");

    /* The VL805 has no firmware of its own; the GPU loads it when told the
       chip has just been reset. */
    say("VL805: asking the firmware to load its firmware");
    {
        static volatile uint32_t msg[8] __attribute__((aligned(16)));
        msg[0] = 8 * 4;
        msg[1] = 0;
        msg[2] = MBOX_TAG_NOTIFY_XHCI_RESET;
        msg[3] = 4;
        msg[4] = 0;
        msg[5] = VL805_PCI_ADDR;
        msg[6] = 0;
        msg[7] = 0;
        int ok = mbox_call(msg, MBOX_CH_PROP);
        say_value(say, ok ? "VL805: firmware answered, result " : "VL805: firmware call FAILED, result ", msg[5]);
    }
    delay_ms(50);
    DBG_STAGE(21);                  /* firmware call for the VL805 done */

    /* Wait for the device to answer config reads. */
    uint32_t id = 0xFFFFFFFFu;
    for (int tries = 0; tries < 100; tries++)
    {
        id = cfg1_read(0);
        if (id != 0xFFFFFFFFu && id != 0)
        {
            break;
        }
        delay_ms(10);
    }
    DBG_STAGE(22);                  /* config read loop over */
    say_value(say, "VL805: vendor/device id ", id);
    if (id != VL805_ID)
    {
        say("VL805: not the expected 0x34831106, stopping");
        return 0;
    }

    /* BAR0 is 64-bit memory, 4 KiB. Keep its type bits, set its address. */
    uint32_t bar0 = cfg1_read(0x10);
    cfg1_write(0x10, XHCI_BUS_ADDR | (bar0 & 0xFu));
    cfg1_write(0x14, 0);
    cfg1_write(0x04, (cfg1_read(0x04) & 0xFFFF0000u) | 0x0006u);
    DBG_STAGE(23);
    say_value(say, "VL805: BAR0 now ", cfg1_read(0x10));

    uint64_t xhci = PCI_MEM_CPU_BASE + (XHCI_BUS_ADDR - PCI_MEM_BUS_BASE);
    say("VL805: ready");
    return xhci;
}

#else /* not a BCM2711 board */

uint64_t pcie_usb_bringup(void (*say)(const char *message))
{
    say("PCIe/USB: not available on this board");
    return 0;
}

#endif