#include <stdint.h>
#include <stddef.h>
#include "arch.h"
#include "power.h"

#define ACPI_SLP_EN (1U << 13)

struct acpi_rsdp {
    char signature[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt_addr;
    uint32_t length;
    uint64_t xsdt_addr;
    uint8_t ext_checksum;
    uint8_t reserved[3];
} __attribute__((packed));

struct acpi_sdt_header {
    char signature[4];
    uint32_t length;
    uint8_t revision;
    uint8_t checksum;
    char oem_id[6];
    char oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
} __attribute__((packed));

struct acpi_fadt {
    struct acpi_sdt_header header;
    uint32_t firmware_ctrl;
    uint32_t dsdt;
    uint8_t reserved1;
    uint8_t preferred_pm_profile;
    uint16_t sci_interrupt;
    uint32_t smi_command_port;
    uint8_t acpi_enable;
    uint8_t acpi_disable;
    uint8_t s4bios_req;
    uint8_t pstate_control;
    uint32_t pm1a_event_block;
    uint32_t pm1b_event_block;
    uint32_t pm1a_control_block;
    uint32_t pm1b_control_block;
    uint32_t pm2_control_block;
    uint32_t pm_timer_block;
    uint32_t gpe0_block;
    uint32_t gpe1_block;
    uint8_t pm1_event_length;
    uint8_t pm1_control_length;
    uint8_t pm2_control_length;
    uint8_t pm_timer_length;
    uint8_t gpe0_length;
    uint8_t gpe1_length;
    uint8_t gpe1_base;
    uint8_t cstate_control;
    uint16_t worst_c2_latency;
    uint16_t worst_c3_latency;
    uint16_t flush_size;
    uint16_t flush_stride;
    uint8_t duty_offset;
    uint8_t duty_width;
    uint8_t day_alarm;
    uint8_t month_alarm;
    uint8_t century;
    uint16_t boot_arch_flags;
    uint8_t reserved2;
    uint32_t flags;
    uint8_t reset_reg[12];
    uint8_t reset_value;
    uint16_t arm_boot_arch;
    uint8_t fadt_minor_version;
    uint64_t x_firmware_control;
    uint64_t x_dsdt;
} __attribute__((packed));

static struct {
    int ready;
    uint32_t smi_cmd;
    uint8_t acpi_enable;
    uint32_t pm1a_cnt;
    uint32_t pm1b_cnt;
    uint16_t slp_typa;
    uint16_t slp_typb;
} g_acpi = {0};

static inline void *phys_to_virt(uint64_t phys, uint64_t hhdm) {
    if (phys == 0) return NULL;
    if (phys >= hhdm) return (void *)(uintptr_t)phys;
    return (void *)(uintptr_t)(phys + hhdm);
}

static int sig_eq(const char *a, const char *b, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

static int acpi_checksum_valid(const void *ptr, size_t len) {
    const uint8_t *p = (const uint8_t *)ptr;
    uint8_t sum = 0;
    for (size_t i = 0; i < len; i++) {
        sum = (uint8_t)(sum + p[i]);
    }
    return sum == 0;
}

static struct acpi_sdt_header *find_sdt(struct acpi_rsdp *rsdp, uint64_t hhdm, const char sig[4]) {
    if (rsdp->revision >= 2 && rsdp->xsdt_addr != 0) {
        struct acpi_sdt_header *xsdt = (struct acpi_sdt_header *)phys_to_virt(rsdp->xsdt_addr, hhdm);
        if (xsdt && xsdt->length >= sizeof(struct acpi_sdt_header) &&
            sig_eq(xsdt->signature, "XSDT", 4) && acpi_checksum_valid(xsdt, xsdt->length)) {
            size_t entries = (xsdt->length - sizeof(struct acpi_sdt_header)) / 8;
            const uint64_t *ptrs = (const uint64_t *)((const uint8_t *)xsdt + sizeof(struct acpi_sdt_header));
            for (size_t i = 0; i < entries; i++) {
                struct acpi_sdt_header *hdr = (struct acpi_sdt_header *)phys_to_virt(ptrs[i], hhdm);
                if (hdr && hdr->length >= sizeof(struct acpi_sdt_header) &&
                    sig_eq(hdr->signature, sig, 4) && acpi_checksum_valid(hdr, hdr->length)) {
                    return hdr;
                }
            }
        }
    }

    if (rsdp->rsdt_addr != 0) {
        struct acpi_sdt_header *rsdt = (struct acpi_sdt_header *)phys_to_virt(rsdp->rsdt_addr, hhdm);
        if (rsdt && rsdt->length >= sizeof(struct acpi_sdt_header) &&
            sig_eq(rsdt->signature, "RSDT", 4) && acpi_checksum_valid(rsdt, rsdt->length)) {
            size_t entries = (rsdt->length - sizeof(struct acpi_sdt_header)) / 4;
            const uint32_t *ptrs = (const uint32_t *)((const uint8_t *)rsdt + sizeof(struct acpi_sdt_header));
            for (size_t i = 0; i < entries; i++) {
                struct acpi_sdt_header *hdr = (struct acpi_sdt_header *)phys_to_virt(ptrs[i], hhdm);
                if (hdr && hdr->length >= sizeof(struct acpi_sdt_header) &&
                    sig_eq(hdr->signature, sig, 4) && acpi_checksum_valid(hdr, hdr->length)) {
                    return hdr;
                }
            }
        }
    }

    return NULL;
}

static uint16_t parse_aml_int(const uint8_t **p, const uint8_t *end) {
    if (*p >= end) return 0;
    uint8_t op = **p;
    if (op == 0x00) {
        (*p)++;
        return 0;
    }
    if (op == 0x01) {
        (*p)++;
        return 1;
    }
    if (op == 0x0A) {
        (*p)++;
        if (*p < end) {
            uint16_t v = **p;
            (*p)++;
            return v;
        }
        return 0;
    }
    if (op == 0x0B) {
        (*p)++;
        if (*p + 1 < end) {
            uint16_t v = (uint16_t)(*p)[0] | ((uint16_t)(*p)[1] << 8);
            (*p) += 2;
            return v;
        }
        return 0;
    }
    if (op == 0x0C) {
        (*p)++;
        if (*p + 3 < end) {
            uint16_t v = (uint16_t)(*p)[0] | ((uint16_t)(*p)[1] << 8);
            (*p) += 4;
            return v;
        }
        return 0;
    }
    (*p)++;
    return op;
}

static int parse_s5_from_dsdt(const struct acpi_sdt_header *dsdt) {
    if (!dsdt || dsdt->length < sizeof(struct acpi_sdt_header)) return 0;
    if (!sig_eq(dsdt->signature, "DSDT", 4)) return 0;
    if (!acpi_checksum_valid(dsdt, dsdt->length)) return 0;

    const uint8_t *aml = (const uint8_t *)dsdt + sizeof(struct acpi_sdt_header);
    size_t len = dsdt->length - sizeof(struct acpi_sdt_header);
    const uint8_t *end = aml + len;

    for (size_t i = 0; i + 8 < len; i++) {
        if (sig_eq((const char *)(aml + i), "_S5_", 4)) {
            if (i > 0 && aml[i - 1] != 0x08 && aml[i - 1] != 0x5C) {
                continue;
            }
            const uint8_t *p = aml + i + 4;
            if (p >= end || *p != 0x12) {
                continue;
            }
            p++;
            if (p >= end) continue;

            uint8_t pkg_lead = *p;
            size_t len_bytes = 1 + (pkg_lead >> 6);
            p += len_bytes;

            if (p >= end) continue;
            uint8_t num_elements = *p++;
            if (num_elements < 2) continue;

            g_acpi.slp_typa = (uint16_t)(parse_aml_int(&p, end) << 10);
            g_acpi.slp_typb = (uint16_t)(parse_aml_int(&p, end) << 10);
            return 1;
        }
    }

    return 0;
}

void power_init(void *rsdp_addr, uint64_t hhdm_offset) {
    g_acpi.ready = 0;
    if (!rsdp_addr || hhdm_offset == 0) {
        return;
    }
    struct acpi_rsdp *rsdp = (struct acpi_rsdp *)phys_to_virt((uint64_t)(uintptr_t)rsdp_addr, hhdm_offset);
    if (!rsdp || !sig_eq(rsdp->signature, "RSD PTR ", 8)) {
        return;
    }
    struct acpi_fadt *fadt = (struct acpi_fadt *)find_sdt(rsdp, hhdm_offset, "FACP");
    if (!fadt || fadt->pm1a_control_block == 0) {
        return;
    }
    uint64_t dsdt_phys = (fadt->header.revision >= 2 && fadt->x_dsdt != 0) ? fadt->x_dsdt : (uint64_t)fadt->dsdt;
    struct acpi_sdt_header *dsdt = (struct acpi_sdt_header *)phys_to_virt(dsdt_phys, hhdm_offset);
    if (!dsdt || !parse_s5_from_dsdt(dsdt)) {
        return;
    }
    g_acpi.smi_cmd = fadt->smi_command_port;
    g_acpi.acpi_enable = fadt->acpi_enable;
    g_acpi.pm1a_cnt = fadt->pm1a_control_block;
    g_acpi.pm1b_cnt = fadt->pm1b_control_block;
    g_acpi.ready = 1;
}

static void kbd_wait_clear(void) {
    for (uint32_t i = 0; i < 100000; i++) {
        if ((inb(0x64) & 0x02) == 0) {
            return;
        }
    }
}

void power_reboot(void) {
    cpu_cli();

    kbd_wait_clear();
    outb(0x64, 0xFE);

    outb(0xCF9, 0x06);

    cpu_triple_fault();
}

void power_shutdown(void) {
    cpu_cli();

    if (g_acpi.ready) {
        if (g_acpi.smi_cmd != 0 && g_acpi.acpi_enable != 0) {
            if ((inw((uint16_t)g_acpi.pm1a_cnt) & 1U) == 0) {
                outb((uint16_t)g_acpi.smi_cmd, g_acpi.acpi_enable);
                for (uint32_t i = 0; i < 1000000; i++) {
                    if ((inw((uint16_t)g_acpi.pm1a_cnt) & 1U) != 0) {
                        break;
                    }
                }
            }
        }

        outw((uint16_t)g_acpi.pm1a_cnt, (uint16_t)(g_acpi.slp_typa | ACPI_SLP_EN));
        if (g_acpi.pm1b_cnt != 0) {
            outw((uint16_t)g_acpi.pm1b_cnt, (uint16_t)(g_acpi.slp_typb | ACPI_SLP_EN));
        }
    }

    outw(0x604, 0x2000);
    outw(0xB004, 0x2000);
    outw(0x4004, 0x3400);
    outw(0x3400, 0x2000);

    cpu_halt_forever();
}
