#include <inttypes.h>
#include <qemu-plugin.h>
#include <stdio.h>
#include <string.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static uint64_t reg(GArray *list, GByteArray *a, const char *name) {
    for (unsigned i = 0; i < list->len; i++) {
        qemu_plugin_reg_descriptor *r = &g_array_index(list, qemu_plugin_reg_descriptor, i);
        if (!strcmp(name, r->name)) {
            uint64_t v = 0;
            g_byte_array_set_size(a, 0);
            if (qemu_plugin_read_register(r->handle, a) == 8)
                memcpy(&v, a->data, 8);
            return v;
        }
    }
    return 0;
}
static uint64_t mem(GByteArray *a, uint64_t addr, unsigned size) {
    uint64_t v = 0;
    g_byte_array_set_size(a, 0);
    if (qemu_plugin_read_memory_vaddr(addr, a, size))
        memcpy(&v, a->data, size);
    return v;
}

static const uint64_t points[] = {0x11ca3690c, 0x11d78be58, 0x11d7ecf24, 0x11d7fb1d8, 0x11d4ba8d0,
                                  0x11da9b6ac, 0x11da9b6bc, 0x11da9b6dc, 0x11da9b5e0, 0x11d781b40,
                                  0x11d4be79c, 0x11d7f3070, 0x11d7f32f0, 0x11d7f1518, 0x11da159d0,
                                  0x11d7948d8, 0x11dae37c0};
static unsigned hits[G_N_ELEMENTS(points)];
static GHashTable *seen;
static GMutex guard;
static void hit(unsigned cpu, void *op) {
    unsigned i = (uintptr_t)op;
    if (i && hits[i] >= (i == 11 || i == 12 ? 2000 : 1000))
        return;
    GArray *r = qemu_plugin_get_registers();
    GByteArray *a = g_byte_array_new();
    uint64_t x0 = reg(r, a, "x0"), x1 = reg(r, a, "x1"), x2 = reg(r, a, "x2"),
             x3 = reg(r, a, "x3"), x4 = reg(r, a, "x4"), lr = reg(r, a, "x30");
    uint64_t first = 0, sg = 0;
    if (i == 14 && x1 != 0x800000 && x1 != 0x2000000 && x1 != 8)
        goto out;
    if (i == 11 || i == 12 || i == 13 || i == 14 || i == 15)
        first = mem(a, 0x117cd5d28, 4);
    if (i == 4) {
        first = mem(a, x0, 4);
        sg = mem(a, x0 + 4, 4);
        if (!first && hits[i] > 5)
            goto out;
    }
    if (i == 8 && !x0 && hits[i] > 5)
        goto out;
    if (i)
        g_atomic_int_inc((gint *)&hits[i]);
    if (!i) {
        if (x2 < 0x450000000ULL || x2 >= 0x4a0000000ULL)
            goto out;
        uint64_t key = x2 ^ (lr << 26) ^ (x0 << 47) ^ (x1 << 56);
        g_mutex_lock(&guard);
        bool fresh =
            g_hash_table_size(seen) < 30000 && g_hash_table_add(seen, (gpointer)(uintptr_t)key);
        g_mutex_unlock(&guard);
        if (!fresh)
            goto out;
    }
    fprintf(stderr,
            "NATIVE cpu=%u pc=%llx lr=%llx x0=%llx x1=%llx x2=%llx x3=%llx x4=%llx vd=%llx "
            "sg=%llx at=%lld\n",
            cpu, points[i], lr, x0, x1, x2, x3, x4, first, sg, g_get_monotonic_time());
out:
    g_array_unref(r);
    g_byte_array_unref(a);
}
static void trans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb) {
    uint64_t start = qemu_plugin_tb_vaddr(tb);
    if (start < 0x11ca36000 || start > 0x11db00000)
        return;
    for (size_t j = 0; j < qemu_plugin_tb_n_insns(tb); j++) {
        struct qemu_plugin_insn *in = qemu_plugin_tb_get_insn(tb, j);
        uint64_t pc = qemu_plugin_insn_vaddr(in);
        for (size_t i = 0; i < G_N_ELEMENTS(points); i++)
            if (pc == points[i])
                qemu_plugin_register_vcpu_insn_exec_cb(in, hit, QEMU_PLUGIN_CB_R_REGS,
                                                       (void *)(uintptr_t)i);
    }
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc,
                                           char **argv) {
    seen = g_hash_table_new(g_direct_hash, g_direct_equal);
    qemu_plugin_register_vcpu_tb_trans_cb(id, trans);
    return 0;
}
