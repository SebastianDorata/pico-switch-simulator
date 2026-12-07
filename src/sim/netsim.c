/*
 * netsim.c - "the wire": hosts, switch and router glued together.
 *
 * Real cables carry frames one after another; here a small FIFO queue plays
 * that role. Hosts and the router never call the switch directly: they put a
 * frame on the queue. netsim_run() takes frames off one at a time, hands each to
 * the switch, and the switch's delivery callback passes copies to the
 * receivers, which may queue replies. Because nobody calls anybody recursively,
 * the narration reads in the same order the packets would travel, and the
 * stack depth stays constant (important on a small MCU).
 *
 * No heap: the queue and the host array are static.
 */

#include "netsim.h"

#include "config.h"
#include "ipv4_addr.h"
#include "mac_addr.h"
#include "mac_table.h"
#include "platform.h"
#include "router.h"
#include "switch_core.h"
#include "trace.h"
#include "vlan.h"

#include <stdio.h>
#include <string.h>

#define RUN_FRAME_LIMIT 500   /* safety net against a forwarding loop */

typedef struct {
    bool        from_cpu;   /* true: router sent it into 'vlan'; false: host on 'port' */
    port_id_t   port;
    vlan_id_t   vlan;
    eth_frame_t frame;
} queued_frame_t;

static queued_frame_t g_queue[FRAME_QUEUE_SIZE];
static unsigned       g_q_head = 0, g_q_count = 0;
static host_t         g_hosts[SWITCH_SIZE];
static void         (*g_activity)(port_id_t port) = NULL;

static void activity(port_id_t port)
{
    if (g_activity && port < SWITCH_SIZE) g_activity(port);
}

static void enqueue(bool from_cpu, port_id_t port, vlan_id_t vlan, const eth_frame_t *f)
{
    char desc[FRAME_DESC_LEN];
    if (g_q_count >= FRAME_QUEUE_SIZE) {
        trace_step(TRACE_SYS, "wire: the frame queue (%u) is full: frame dropped (%s)",
                   (unsigned)FRAME_QUEUE_SIZE, frame_describe(f, desc));
        return;
    }
    queued_frame_t *q = &g_queue[(g_q_head + g_q_count) % FRAME_QUEUE_SIZE];
    q->from_cpu = from_cpu;
    q->port = port;
    q->vlan = vlan;
    q->frame = *f;
    g_q_count++;
}

static void on_host_tx(host_t *h, const eth_frame_t *f)
{
    enqueue(false, h->port, VLAN_NONE, f);
}

static void on_router_tx(vlan_id_t vlan, const eth_frame_t *f)
{
    enqueue(true, PORT_CPU, vlan, f);
}

static void on_deliver(port_id_t egress, vlan_id_t vlan, const eth_frame_t *f)
{
    if (egress == PORT_CPU) {
        router_receive(vlan, f);
    } else if (egress < SWITCH_SIZE) {
        activity(egress);
        host_receive(&g_hosts[egress], f);   /* ignores it if nothing is attached */
    }
}

void netsim_init(void)
{
    /* Order matters: tables first, then the router (which writes into them). The
     * activity hook is deliberately kept: it belongs to the board, not the run. */
    mac_table_init();
    vlan_init();
    switch_init(on_deliver);
    router_init(on_router_tx);
    host_set_tx(on_host_tx);
    memset(g_hosts, 0, sizeof g_hosts);
    memset(g_queue, 0, sizeof g_queue);
    g_q_head = g_q_count = 0;

    router_add_svi(10, IPV4(192, 168, 10, 1), 24);
    router_add_svi(20, IPV4(192, 168, 20, 1), 24);
}

void netsim_set_activity_hook(void (*hook)(port_id_t port)) { g_activity = hook; }

void netsim_run(void)
{
    unsigned processed = 0;
    for (;;) {
        while (g_q_count > 0) {
            queued_frame_t q = g_queue[g_q_head];   /* copy: handlers may enqueue */
            g_q_head = (g_q_head + 1) % FRAME_QUEUE_SIZE;
            g_q_count--;
            if (++processed > RUN_FRAME_LIMIT) {
                trace_step(TRACE_SYS, "wire: more than %u frames in one run: stopping (loop?)",
                           (unsigned)RUN_FRAME_LIMIT);
                g_q_count = 0;
                return;
            }
            if (q.from_cpu) {
                switch_ingress_cpu(q.vlan, &q.frame);
            } else {
                activity(q.port);
                switch_ingress(q.port, &q.frame);
            }
        }
        /* Wire idle: anything still waiting for an ARP answer will never get one. */
        router_report_unresolved();
        for (unsigned p = 0; p < SWITCH_SIZE; p++) host_report_unresolved(&g_hosts[p]);
        if (g_q_count == 0) break;
    }
}

void netsim_tick(uint32_t now_ms) { switch_tick(now_ms); }

const host_t *netsim_host(port_id_t port)
{
    if (port >= SWITCH_SIZE || !g_hosts[port].attached) return NULL;
    return &g_hosts[port];
}

static bool mac_in_use(const mac_addr_t *m)
{
    if (mac_equal(m, router_mac())) return true;
    for (unsigned p = 0; p < SWITCH_SIZE; p++)
        if (g_hosts[p].attached && mac_equal(&g_hosts[p].mac, m)) return true;
    return false;
}

bool netsim_port_link_up(port_id_t port, const DeviceName *name)
{
    mac_addr_t mac;
    char ms[MAC_STR_LEN];
    vlan_id_t vlan;
    const svi_t *svi;

    DeviceName dn;

    if (port >= SWITCH_SIZE || !name) return false;
    dn = *name;   /* copy: 'name' may point into the host we are about to replace */
    vlan = vlan_get_port(port);
    svi = router_svi_for_vlan(vlan);
    if (!svi) {
        trace_step(TRACE_SYS, "port %u is in VLAN %u which has no gateway (SVI): not attaching",
                   (unsigned)port + 1u, (unsigned)vlan);
        return false;
    }
    if (g_hosts[port].attached) netsim_port_link_down(port);

    trace_banner("Port %u: device plugged in (VLAN %u %s)", (unsigned)port + 1u,
                 (unsigned)vlan, vlan_name(vlan));

    device_derive_mac(&dn, &mac);
    if (mac_in_use(&mac)) {
        char before[MAC_STR_LEN];
        mac_format(&mac, before);
        while (mac_in_use(&mac)) mac.octet[5]++;
        trace_step(TRACE_DEV, "MAC %s is already taken on this switch (two devices must never "
                   "share a MAC); bumping the last octet to get %s", before,
                   mac_format(&mac, ms));
    }

    {
        ipv4_addr_t ip = (svi->ip & ipv4_netmask(svi->prefix_len)) +
                         (ipv4_addr_t)(HOST_IP_FIRST_OCTET_OFFSET + port);
        host_init(&g_hosts[port], port, &dn, &mac, ip, svi->prefix_len, svi->ip);
    }
    switch_set_link(port, true);
    host_announce(&g_hosts[port]);
    netsim_run();

    trace_banner("Connectivity check: port %u pings its gateway", (unsigned)port + 1u);
    host_ping(&g_hosts[port], svi->ip);
    netsim_run();

    mac_table_print();
    netsim_print_hosts();
    return true;
}

void netsim_port_link_down(port_id_t port)
{
    if (port >= SWITCH_SIZE) return;
    if (!g_hosts[port].attached) {
        trace_step(TRACE_SYS, "port %u: nothing is plugged in, nothing to remove",
                   (unsigned)port + 1u);
        return;
    }
    trace_banner("Port %u: device unplugged", (unsigned)port + 1u);
    switch_set_link(port, false);   /* flushes the port's learned MACs */
    arp_cache_init(&g_hosts[port].arp);
    memset(&g_hosts[port], 0, sizeof g_hosts[port]);
    trace_step(TRACE_HOST, "host on port %u removed (its IP, MAC and ARP cache are gone)",
               (unsigned)port + 1u);
}

bool netsim_ping(port_id_t src_port, ipv4_addr_t dst_ip)
{
    char d[IPV4_STR_LEN];
    if (src_port >= SWITCH_SIZE || !g_hosts[src_port].attached) {
        trace_step(TRACE_SYS, "ping: nothing is plugged into port %u",
                   (unsigned)src_port + 1u);
        return false;
    }
    trace_banner("ping from port %u to %s", (unsigned)src_port + 1u, ipv4_format(dst_ip, d));
    host_ping(&g_hosts[src_port], dst_ip);
    netsim_run();
    if (g_hosts[src_port].ping_reply_seen)
        trace_step(TRACE_SYS, "result: ping %s succeeded", d);
    else
        trace_step(TRACE_SYS, "result: ping %s got NO reply", d);
    return g_hosts[src_port].ping_reply_seen;
}

bool netsim_set_port_vlan(port_id_t port, vlan_id_t vlan)
{
    char name[16];

    if (port >= SWITCH_SIZE || vlan < 1 || vlan > 254) return false;
    if (vlan_get_port(port) == vlan) {
        trace_step(TRACE_L2, "port %u is already in VLAN %u", (unsigned)port + 1u,
                   (unsigned)vlan);
        return true;
    }
    snprintf(name, sizeof name, "VLAN%u", (unsigned)vlan);
    if (!vlan_create(vlan, name)) return false;
    if (!router_svi_for_vlan(vlan) &&
        !router_add_svi(vlan, IPV4(192, 168, vlan, 1), 24))
        return false;

    trace_banner("Port %u moves to VLAN %u", (unsigned)port + 1u, (unsigned)vlan);
    mac_table_flush_port(port);   /* what we learned there belongs to the old VLAN */
    vlan_set_port(port, vlan);

    if (g_hosts[port].attached) {
        const svi_t *svi = router_svi_for_vlan(vlan);
        DeviceName dn = g_hosts[port].name;   /* copy: host_init wipes the struct first */
        mac_addr_t mac = g_hosts[port].mac;
        ipv4_addr_t ip = (svi->ip & ipv4_netmask(svi->prefix_len)) +
                         (ipv4_addr_t)(HOST_IP_FIRST_OCTET_OFFSET + port);
        trace_step(TRACE_HOST, "the host keeps its MAC but must be re-addressed for the new "
                   "subnet (as if it asked DHCP again)");
        host_init(&g_hosts[port], port, &dn, &mac, ip, svi->prefix_len, svi->ip);
        host_announce(&g_hosts[port]);
        netsim_run();
    }
    return true;
}

void netsim_print_hosts(void)
{
    bool any = false;
    printf("\nAttached hosts\n");
    for (unsigned p = 0; p < SWITCH_SIZE; p++) {
        char ms[MAC_STR_LEN], ip[IPV4_STR_LEN], gw[IPV4_STR_LEN];
        const host_t *h = &g_hosts[p];
        if (!h->attached) continue;
        if (!any)
            printf("  %-5s %-24s %-17s %-16s %-16s\n", "port", "name", "MAC", "IP", "gateway");
        any = true;
        printf("  %-5u %-24.24s %-17s %-16s %-16s\n", p + 1u, h->name.fullName,
               mac_format(&h->mac, ms), ipv4_format(h->ip, ip), ipv4_format(h->gateway, gw));
    }
    if (!any) printf("  (none)\n");
    printf("\n");
}

void netsim_print_host_arp(void)
{
    for (unsigned p = 0; p < SWITCH_SIZE; p++) {
        char label[96];
        if (!g_hosts[p].attached) continue;
        snprintf(label, sizeof label, "%s (port %u)", g_hosts[p].name.productName, p + 1u);
        arp_cache_print(&g_hosts[p].arp, label);
    }
    router_print_arp();
}
