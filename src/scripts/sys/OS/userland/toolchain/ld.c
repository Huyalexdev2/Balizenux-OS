#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>

#define ET_REL     1
#define ET_EXEC    2
#define EM_X86_64  62
#define PT_LOAD    1
#define PF_X       1
#define PF_W       2
#define PF_R       4

#define SHT_PROGBITS 1
#define SHT_SYMTAB   2
#define SHT_STRTAB   3
#define SHT_RELA     4
#define SHT_NOBITS   8

#define SHF_WRITE     1
#define SHF_ALLOC     2
#define SHF_EXECINSTR 4

#define R_X86_64_NONE  0
#define R_X86_64_64    1
#define R_X86_64_PC32  2
#define R_X86_64_PLT32 4
#define R_X86_64_32    10
#define R_X86_64_32S   11
#define R_X86_64_PC64  24

struct elf64_ehdr {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} __attribute__((packed));

struct elf64_phdr {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} __attribute__((packed));

struct elf64_shdr {
    uint32_t sh_name;
    uint32_t sh_type;
    uint64_t sh_flags;
    uint64_t sh_addr;
    uint64_t sh_offset;
    uint64_t sh_size;
    uint32_t sh_link;
    uint32_t sh_info;
    uint64_t sh_addralign;
    uint64_t sh_entsize;
} __attribute__((packed));

struct elf64_sym {
    uint32_t st_name;
    uint8_t  st_info;
    uint8_t  st_other;
    uint16_t st_shndx;
    uint64_t st_value;
    uint64_t st_size;
} __attribute__((packed));

struct elf64_rela {
    uint64_t r_offset;
    uint64_t r_info;
    int64_t  r_addend;
} __attribute__((packed));

struct obj_sec_map {
    int grp;
    uint64_t out_offset;
};

struct obj_file {
    uint8_t *buf;
    size_t size;
    const struct elf64_ehdr *eh;
    const struct elf64_shdr *sh;
    const struct elf64_sym *syms;
    int nsyms;
    const char *strtab;
    struct obj_sec_map *sec_map;
    uint64_t *sym_addrs;
};

struct global_sym {
    char name[128];
    uint64_t vaddr;
    int defined;
};

struct ar_member {
    uint8_t *data;
    size_t size;
    int loaded;
};

static struct obj_file objs[128];
static int nobjs = 0;

static struct ar_member ar_mems[256];
static int nar_mems = 0;

static struct global_sym gsyms[4096];
static int ngsyms = 0;

static uint8_t *grp_buf[4] = { NULL, NULL, NULL, NULL };
static size_t grp_size[4] = { 0, 0, 0, 0 };
static size_t grp_cap[4] = { 0, 0, 0, 0 };
static uint64_t grp_vaddr[4] = { 0, 0, 0, 0 };

static uint8_t *read_whole(const char *path, size_t *out_sz) {
    FILE *fp = fopen(path, "r");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0) { fclose(fp); return NULL; }
    uint8_t *b = (uint8_t *)malloc((size_t)sz);
    if (!b) { fclose(fp); return NULL; }
    *out_sz = fread(b, 1, (size_t)sz, fp);
    fclose(fp);
    return b;
}

static int find_gsym(const char *name) {
    for (int i = 0; i < ngsyms; i++) {
        if (strcmp(gsyms[i].name, name) == 0) return i;
    }
    return -1;
}

static void add_gsym(const char *name, uint64_t vaddr, int defined) {
    int idx = find_gsym(name);
    if (idx < 0) {
        if (ngsyms >= 4096) return;
        idx = ngsyms++;
        strncpy(gsyms[idx].name, name, sizeof(gsyms[idx].name) - 1);
        gsyms[idx].name[sizeof(gsyms[idx].name) - 1] = '\0';
        gsyms[idx].vaddr = vaddr;
        gsyms[idx].defined = defined;
    } else if (defined && !gsyms[idx].defined) {
        gsyms[idx].vaddr = vaddr;
        gsyms[idx].defined = 1;
    }
}

static int classify_sec(const struct elf64_shdr *sh) {
    if (!(sh->sh_flags & SHF_ALLOC)) return -1;
    if (sh->sh_type == SHT_NOBITS) return 3;
    if (sh->sh_flags & SHF_EXECINSTR) return 0;
    if (sh->sh_flags & SHF_WRITE) return 2;
    return 1;
}

static int load_object_mem(uint8_t *buf, size_t sz) {
    if (nobjs >= 128 || sz < sizeof(struct elf64_ehdr)) return -1;
    const struct elf64_ehdr *eh = (const struct elf64_ehdr *)buf;
    if (eh->e_ident[0] != 0x7F || eh->e_ident[1] != 'E' || eh->e_type != ET_REL) return -1;

    struct obj_file *o = &objs[nobjs++];
    memset(o, 0, sizeof(*o));
    o->buf = buf;
    o->size = sz;
    o->eh = eh;
    o->sh = (const struct elf64_shdr *)(buf + eh->e_shoff);
    o->sec_map = (struct obj_sec_map *)calloc(eh->e_shnum, sizeof(struct obj_sec_map));

    for (uint16_t i = 0; i < eh->e_shnum; i++) {
        o->sec_map[i].grp = classify_sec(&o->sh[i]);
        if (o->sh[i].sh_type == SHT_SYMTAB) {
            o->syms = (const struct elf64_sym *)(buf + o->sh[i].sh_offset);
            o->nsyms = (int)(o->sh[i].sh_size / sizeof(struct elf64_sym));
            o->strtab = (const char *)(buf + o->sh[o->sh[i].sh_link].sh_offset);
        }
    }
    o->sym_addrs = (uint64_t *)calloc((size_t)(o->nsyms + 1), sizeof(uint64_t));

    for (int i = 1; i < o->nsyms; i++) {
        uint8_t bind = o->syms[i].st_info >> 4;
        if (bind == 1 || bind == 2) {
            const char *sname = o->strtab + o->syms[i].st_name;
            if (o->syms[i].st_shndx == 0) {
                add_gsym(sname, 0, 0);
            } else {
                add_gsym(sname, 0, 1);
            }
        }
    }
    return 0;
}

static void parse_ar(uint8_t *buf, size_t sz) {
    if (sz < 8 || memcmp(buf, "!<arch>\n", 8) != 0) return;
    size_t off = 8;
    while (off + 60 <= sz && nar_mems < 256) {
        const char *hdr = (const char *)(buf + off);
        char szbuf[11];
        memcpy(szbuf, hdr + 48, 10);
        szbuf[10] = '\0';
        size_t msz = (size_t)strtoull(szbuf, NULL, 10);
        off += 60;
        if (off + msz > sz) break;
        int is_meta = (hdr[0] == '/' && (hdr[1] == ' ' || hdr[1] == '/'));
        if (!is_meta && msz >= sizeof(struct elf64_ehdr)) {
            const struct elf64_ehdr *eh = (const struct elf64_ehdr *)(buf + off);
            if (eh->e_ident[0] == 0x7F && eh->e_ident[1] == 'E' && eh->e_type == ET_REL) {
                ar_mems[nar_mems].data = buf + off;
                ar_mems[nar_mems].size = msz;
                ar_mems[nar_mems].loaded = 0;
                nar_mems++;
            }
        }
        off += msz;
        if (off & 1U) off++;
    }
}

static int member_defines_needed(const struct ar_member *m) {
    const struct elf64_ehdr *eh = (const struct elf64_ehdr *)m->data;
    const struct elf64_shdr *sh = (const struct elf64_shdr *)(m->data + eh->e_shoff);
    for (uint16_t i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_SYMTAB) continue;
        const struct elf64_sym *syms = (const struct elf64_sym *)(m->data + sh[i].sh_offset);
        int nsyms = (int)(sh[i].sh_size / sizeof(struct elf64_sym));
        const char *str = (const char *)(m->data + sh[sh[i].sh_link].sh_offset);
        for (int s = 1; s < nsyms; s++) {
            uint8_t bind = syms[s].st_info >> 4;
            if ((bind == 1 || bind == 2) && syms[s].st_shndx != 0) {
                int gi = find_gsym(str + syms[s].st_name);
                if (gi >= 0 && !gsyms[gi].defined) return 1;
            }
        }
    }
    return 0;
}

static void append_grp(int g, const void *data, size_t len, size_t align, uint64_t *out_off) {
    if (align < 1) align = 1;
    size_t aligned = (grp_size[g] + align - 1) & ~(align - 1);
    if (g != 3) {
        if (aligned + len > grp_cap[g]) {
            size_t nc = grp_cap[g] ? grp_cap[g] * 2 : 8192;
            while (nc < aligned + len) nc *= 2;
            grp_buf[g] = (uint8_t *)realloc(grp_buf[g], nc);
            grp_cap[g] = nc;
        }
        if (aligned > grp_size[g]) memset(grp_buf[g] + grp_size[g], 0, aligned - grp_size[g]);
        if (len > 0 && data) memcpy(grp_buf[g] + aligned, data, len);
    }
    *out_off = aligned;
    grp_size[g] = aligned + len;
}

int main(int argc, char **argv) {
    const char *out_path = "a.out";
    const char *entry_sym = "_start";
    const char *lib_dirs[16] = { "/usr/lib", "/lib" };
    int n_ldirs = 2;
    const char *inputs[128];
    int n_in = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) out_path = argv[++i];
        else if (strcmp(argv[i], "-e") == 0 && i + 1 < argc) entry_sym = argv[++i];
        else if (strncmp(argv[i], "-L", 2) == 0 && n_ldirs < 16) lib_dirs[n_ldirs++] = argv[i] + 2;
        else if (strcmp(argv[i], "-T") == 0 && i + 1 < argc) i++;
        else if (strcmp(argv[i], "-static") == 0 || strcmp(argv[i], "-nostdlib") == 0) {}
        else if (strncmp(argv[i], "--", 2) == 0 || strcmp(argv[i], "-m") == 0) {
            if (strcmp(argv[i], "-m") == 0 && i + 1 < argc) i++;
        } else if (strncmp(argv[i], "-l", 2) == 0 && n_in < 128) {
            char lpath[256];
            for (int d = 0; d < n_ldirs; d++) {
                snprintf(lpath, sizeof(lpath), "%s/lib%s.a", lib_dirs[d], argv[i] + 2);
                struct stat st;
                if (stat(lpath, &st) == 0) {
                    inputs[n_in++] = strdup(lpath);
                    break;
                }
            }
        } else if (argv[i][0] != '-' && n_in < 128) {
            inputs[n_in++] = argv[i];
        }
    }

    if (n_in == 0) {
        fprintf(stderr, "ld: no input files\n");
        return 1;
    }

    add_gsym(entry_sym, 0, 0);

    for (int i = 0; i < n_in; i++) {
        size_t sz = 0;
        uint8_t *buf = read_whole(inputs[i], &sz);
        if (!buf) { perror(inputs[i]); return 1; }
        if (sz >= 8 && memcmp(buf, "!<arch>\n", 8) == 0) {
            parse_ar(buf, sz);
        } else {
            load_object_mem(buf, sz);
        }
    }

    int added = 1;
    while (added) {
        added = 0;
        for (int i = 0; i < nar_mems; i++) {
            if (!ar_mems[i].loaded && member_defines_needed(&ar_mems[i])) {
                ar_mems[i].loaded = 1;
                load_object_mem(ar_mems[i].data, ar_mems[i].size);
                added = 1;
            }
        }
    }

    for (int oi = 0; oi < nobjs; oi++) {
        struct obj_file *o = &objs[oi];
        for (uint16_t si = 0; si < o->eh->e_shnum; si++) {
            int g = o->sec_map[si].grp;
            if (g < 0) continue;
            const void *src = (o->sh[si].sh_type == SHT_NOBITS) ? NULL : (o->buf + o->sh[si].sh_offset);
            append_grp(g, src, o->sh[si].sh_size, o->sh[si].sh_addralign, &o->sec_map[si].out_offset);
        }
    }

    uint64_t base_vaddr = 0x00400000ULL;
    uint64_t file_hdrs = (sizeof(struct elf64_ehdr) + 3 * sizeof(struct elf64_phdr) + 4095ULL) & ~4095ULL;
    uint64_t cur_va = base_vaddr + file_hdrs;

    grp_vaddr[0] = cur_va;
    cur_va = (cur_va + grp_size[0] + 4095ULL) & ~4095ULL;
    if (grp_vaddr[0] == cur_va) cur_va += 4096ULL;

    grp_vaddr[1] = cur_va;
    cur_va = (cur_va + grp_size[1] + 4095ULL) & ~4095ULL;
    if (grp_vaddr[1] == cur_va) cur_va += 4096ULL;

    grp_vaddr[2] = cur_va;
    grp_vaddr[3] = cur_va + grp_size[2];

    for (int oi = 0; oi < nobjs; oi++) {
        struct obj_file *o = &objs[oi];
        for (int si = 1; si < o->nsyms; si++) {
            uint16_t shndx = o->syms[si].st_shndx;
            if (shndx > 0 && shndx < o->eh->e_shnum) {
                int g = o->sec_map[shndx].grp;
                if (g >= 0) {
                    uint64_t addr = grp_vaddr[g] + o->sec_map[shndx].out_offset + o->syms[si].st_value;
                    o->sym_addrs[si] = addr;
                    uint8_t bind = o->syms[si].st_info >> 4;
                    if (bind == 1 || bind == 2) {
                        const char *sname = o->strtab + o->syms[si].st_name;
                        int gi = find_gsym(sname);
                        if (gi >= 0) gsyms[gi].vaddr = addr;
                    }
                }
            } else if (shndx == 0xFFF2U) {
                size_t sz = o->syms[si].st_size ? o->syms[si].st_size : 8;
                uint64_t off = 0;
                append_grp(3, NULL, sz, 8, &off);
                uint64_t addr = grp_vaddr[2] + grp_size[2] + off;
                o->sym_addrs[si] = addr;
                const char *sname = o->strtab + o->syms[si].st_name;
                add_gsym(sname, addr, 1);
                int gi = find_gsym(sname);
                if (gi >= 0) gsyms[gi].vaddr = addr;
            }
        }
    }

    for (int oi = 0; oi < nobjs; oi++) {
        struct obj_file *o = &objs[oi];
        for (int si = 1; si < o->nsyms; si++) {
            if (o->syms[si].st_shndx == 0) {
                const char *sname = o->strtab + o->syms[si].st_name;
                int gi = find_gsym(sname);
                if (gi >= 0 && gsyms[gi].defined) {
                    o->sym_addrs[si] = gsyms[gi].vaddr;
                } else if (sname[0]) {
                    fprintf(stderr, "ld: undefined reference to '%s'\n", sname);
                    return 1;
                }
            }
        }
    }

    for (int oi = 0; oi < nobjs; oi++) {
        struct obj_file *o = &objs[oi];
        for (uint16_t ri = 0; ri < o->eh->e_shnum; ri++) {
            if (o->sh[ri].sh_type != SHT_RELA) continue;
            uint32_t target_sec = o->sh[ri].sh_info;
            int g = o->sec_map[target_sec].grp;
            if (g < 0 || g == 3) continue;
            const struct elf64_rela *rel = (const struct elf64_rela *)(o->buf + o->sh[ri].sh_offset);
            size_t cnt = o->sh[ri].sh_size / sizeof(struct elf64_rela);
            for (size_t k = 0; k < cnt; k++) {
                uint32_t sym_i = (uint32_t)(rel[k].r_info >> 32);
                uint32_t rtype = (uint32_t)(rel[k].r_info & 0xFFFFFFFFU);
                uint64_t S = o->sym_addrs[sym_i];
                int64_t A = rel[k].r_addend;
                uint64_t off_in_grp = o->sec_map[target_sec].out_offset + rel[k].r_offset;
                uint64_t P = grp_vaddr[g] + off_in_grp;
                uint8_t *loc = grp_buf[g] + off_in_grp;

                if (rtype == R_X86_64_64) {
                    uint64_t v = (uint64_t)((int64_t)S + A);
                    memcpy(loc, &v, 8);
                } else if (rtype == R_X86_64_PC32 || rtype == R_X86_64_PLT32) {
                    int32_t v = (int32_t)((int64_t)S + A - (int64_t)P);
                    memcpy(loc, &v, 4);
                } else if (rtype == R_X86_64_32 || rtype == R_X86_64_32S) {
                    int32_t v = (int32_t)((int64_t)S + A);
                    memcpy(loc, &v, 4);
                } else if (rtype == R_X86_64_PC64) {
                    int64_t v = (int64_t)S + A - (int64_t)P;
                    memcpy(loc, &v, 8);
                }
            }
        }
    }

    int ent_i = find_gsym(entry_sym);
    if (ent_i < 0 || !gsyms[ent_i].defined) {
        fprintf(stderr, "ld: entry symbol '%s' not found\n", entry_sym);
        return 1;
    }

    uint64_t off0 = file_hdrs;
    uint64_t off1 = off0 + ((grp_size[0] + 4095ULL) & ~4095ULL);
    if (off1 == off0) off1 += 4096ULL;
    uint64_t off2 = off1 + ((grp_size[1] + 4095ULL) & ~4095ULL);
    if (off2 == off1) off2 += 4096ULL;

    struct elf64_ehdr eh;
    memset(&eh, 0, sizeof(eh));
    eh.e_ident[0] = 0x7F; eh.e_ident[1] = 'E'; eh.e_ident[2] = 'L'; eh.e_ident[3] = 'F';
    eh.e_ident[4] = 2; eh.e_ident[5] = 1; eh.e_ident[6] = 1;
    eh.e_type = ET_EXEC;
    eh.e_machine = EM_X86_64;
    eh.e_version = 1;
    eh.e_entry = gsyms[ent_i].vaddr;
    eh.e_phoff = sizeof(eh);
    eh.e_ehsize = sizeof(eh);
    eh.e_phentsize = sizeof(struct elf64_phdr);
    eh.e_phnum = 3;

    struct elf64_phdr ph[3];
    memset(ph, 0, sizeof(ph));

    ph[0].p_type = PT_LOAD;
    ph[0].p_flags = PF_R | PF_X;
    ph[0].p_offset = off0;
    ph[0].p_vaddr = grp_vaddr[0];
    ph[0].p_paddr = grp_vaddr[0];
    ph[0].p_filesz = grp_size[0];
    ph[0].p_memsz = grp_size[0];
    ph[0].p_align = 0x1000;

    ph[1].p_type = PT_LOAD;
    ph[1].p_flags = PF_R;
    ph[1].p_offset = off1;
    ph[1].p_vaddr = grp_vaddr[1];
    ph[1].p_paddr = grp_vaddr[1];
    ph[1].p_filesz = grp_size[1];
    ph[1].p_memsz = grp_size[1];
    ph[1].p_align = 0x1000;

    ph[2].p_type = PT_LOAD;
    ph[2].p_flags = PF_R | PF_W;
    ph[2].p_offset = off2;
    ph[2].p_vaddr = grp_vaddr[2];
    ph[2].p_paddr = grp_vaddr[2];
    ph[2].p_filesz = grp_size[2];
    ph[2].p_memsz = grp_size[2] + grp_size[3];
    ph[2].p_align = 0x1000;

    FILE *out = fopen(out_path, "w");
    if (!out) { perror(out_path); return 1; }
    fwrite(&eh, 1, sizeof(eh), out);
    fwrite(ph, 1, sizeof(ph), out);

    size_t pos = sizeof(eh) + sizeof(ph);
    while (pos < off0) { fputc(0, out); pos++; }
    if (grp_size[0] > 0) fwrite(grp_buf[0], 1, grp_size[0], out);
    pos += grp_size[0];
    while (pos < off1) { fputc(0, out); pos++; }
    if (grp_size[1] > 0) fwrite(grp_buf[1], 1, grp_size[1], out);
    pos += grp_size[1];
    while (pos < off2) { fputc(0, out); pos++; }
    if (grp_size[2] > 0) fwrite(grp_buf[2], 1, grp_size[2], out);
    fclose(out);
    chmod(out_path, 0755);
    return 0;
}
