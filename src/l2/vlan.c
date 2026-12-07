/*
 * vlan.c - VLAN definitions and access-port membership.
 *
 * A VLAN is a broadcast domain: the switch only floods a broadcast to ports in
 * the SAME VLAN as the port it arrived on. Same hardware, separate "virtual"
 * switches. Each front-panel port here is an access port in exactly one VLAN,
 * so membership is just one vlan id per port: a tiny array indexed by port
 * (Weiss: pick the simplest structure that fits the data size).
 *
 * Static storage only: a small MCU wants memory that is known at build time.
 */

#include "vlan.h"

#include "config.h"
#include "trace.h"

#include <stdio.h>
#include <string.h>

#define VLAN_NAME_MAX 15
#define VLAN_ID_MAX   254

typedef struct {
    bool      in_use;
    vlan_id_t id;
    char      name[VLAN_NAME_MAX + 1];
    bool      cpu_member;   /* routing engine (SVI) attached */
} vlan_entry_t;

static vlan_entry_t g_vlans[VLAN_TABLE_SIZE];
static vlan_id_t    g_port_vlan[SWITCH_SIZE];

static vlan_entry_t *find(vlan_id_t vlan)
{
    if (vlan < 1 || vlan > VLAN_ID_MAX) return NULL;
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++)
        if (g_vlans[i].in_use && g_vlans[i].id == vlan) return &g_vlans[i];
    return NULL;
}

/* Quiet creation used for the defaults at start-up. */
static void create_quiet(vlan_id_t vlan, const char *name)
{
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++) {
        if (!g_vlans[i].in_use) {
            memset(&g_vlans[i], 0, sizeof g_vlans[i]);
            g_vlans[i].in_use = true;
            g_vlans[i].id = vlan;
            strncpy(g_vlans[i].name, name, VLAN_NAME_MAX);
            return;
        }
    }
}

void vlan_init(void)
{
    memset(g_vlans, 0, sizeof g_vlans);
    for (unsigned p = 0; p < SWITCH_SIZE; p++) g_port_vlan[p] = VLAN_NONE;

    create_quiet(10, "USERS");
    create_quiet(20, "SERVERS");
    /* Defaults: ports 1,2 in VLAN 10; port 3 in VLAN 20 (0-based 0,1 / 2). */
    if (SWITCH_SIZE > 0) g_port_vlan[0] = 10;
    if (SWITCH_SIZE > 1) g_port_vlan[1] = 10;
    if (SWITCH_SIZE > 2) g_port_vlan[2] = 20;
}

bool vlan_create(vlan_id_t vlan, const char *name)
{
    if (vlan < 1 || vlan > VLAN_ID_MAX) {
        trace_step(TRACE_L2, "VLAN %u rejected: valid ids are 1..%u", (unsigned)vlan, VLAN_ID_MAX);
        return false;
    }
    if (find(vlan)) return true;   /* already there: name unchanged */
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++) {
        if (!g_vlans[i].in_use) {
            create_quiet(vlan, name ? name : "");
            trace_step(TRACE_L2, "VLAN %u \"%s\" created: a new, empty broadcast domain",
                       (unsigned)vlan, g_vlans[i].name);
            return true;
        }
    }
    trace_step(TRACE_L2, "VLAN %u not created: the VLAN table is full (%u entries)",
               (unsigned)vlan, (unsigned)VLAN_TABLE_SIZE);
    return false;
}

bool vlan_exists(vlan_id_t vlan) { return find(vlan) != NULL; }

const char *vlan_name(vlan_id_t vlan)
{
    const vlan_entry_t *v = find(vlan);
    return v ? v->name : "?";
}

bool vlan_set_port(port_id_t port, vlan_id_t vlan)
{
    if (port >= SWITCH_SIZE || !find(vlan)) return false;
    if (g_port_vlan[port] == vlan) return true;
    g_port_vlan[port] = vlan;
    trace_step(TRACE_L2, "port %u is now an access port in VLAN %u (%s): its broadcasts "
               "reach only VLAN %u", (unsigned)port + 1u, (unsigned)vlan, vlan_name(vlan),
               (unsigned)vlan);
    return true;
}

vlan_id_t vlan_get_port(port_id_t port)
{
    return port < SWITCH_SIZE ? g_port_vlan[port] : VLAN_NONE;
}

void vlan_set_cpu_member(vlan_id_t vlan, bool member)
{
    vlan_entry_t *v = find(vlan);
    if (v) v->cpu_member = member;
}

bool vlan_cpu_is_member(vlan_id_t vlan)
{
    const vlan_entry_t *v = find(vlan);
    return v && v->cpu_member;
}

size_t vlan_members(vlan_id_t vlan, port_id_t *out, size_t max)
{
    size_t count = 0;
    if (!find(vlan)) return 0;
    for (unsigned p = 0; p < SWITCH_SIZE; p++) {
        if (g_port_vlan[p] == vlan) {
            if (out && count < max) out[count] = (port_id_t)p;
            count++;
        }
    }
    return count;
}

void vlan_print(void)
{
    printf("\nVLANs (each one is a separate broadcast domain)\n");
    printf("  %-5s %-10s %-14s %s\n", "VLAN", "name", "ports", "CPU (SVI)");
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++) {
        const vlan_entry_t *v = &g_vlans[i];
        char ports[32] = "";
        size_t used = 0;
        if (!v->in_use) continue;
        for (unsigned p = 0; p < SWITCH_SIZE; p++) {
            if (g_port_vlan[p] == v->id && used + 4 < sizeof ports)
                used += (size_t)snprintf(ports + used, sizeof ports - used, "%s%u",
                                         used ? "," : "", p + 1u);
        }
        printf("  %-5u %-10s %-14s %s\n", (unsigned)v->id, v->name,
               used ? ports : "-", v->cpu_member ? "member" : "-");
    }
    printf("\n");
}
