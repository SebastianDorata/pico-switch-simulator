/*
 * switch_core.c - the forwarding engine: learn, flood, forward, filter.
 *
 * A hub repeats every frame out of every port. A switch is smarter, and the
 * whole difference is one table (mac_table.c): it LEARNS which port each
 * source MAC lives on, then sends later frames for that MAC out of that one
 * port. Only when it has no entry (or the frame is a broadcast) does it fall
 * back to flooding, and flooding stays inside the VLAN (vlan.c).
 *
 * This module only decides. Delivery is a callback, so it knows nothing about
 * hosts or the router. No heap: link state is a small static array.
 */

#include "switch_core.h"

#include "config.h"
#include "mac_addr.h"
#include "mac_table.h"
#include "platform.h"
#include "trace.h"
#include "vlan.h"

#include <stdio.h>
#include <string.h>

static switch_deliver_fn g_deliver = NULL;
static bool              g_link_up[SWITCH_SIZE];

static void port_label(port_id_t port, char out[24])
{
    if (port == PORT_CPU) snprintf(out, 24, "CPU");
    else                  snprintf(out, 24, "port %u", (unsigned)port + 1u);
}

void switch_init(switch_deliver_fn deliver)
{
    g_deliver = deliver;
    for (unsigned p = 0; p < SWITCH_SIZE; p++) g_link_up[p] = false;
}

void switch_set_link(port_id_t port, bool up)
{
    if (port >= SWITCH_SIZE) return;
    if (g_link_up[port] == up) return;
    g_link_up[port] = up;
    if (up) {
        trace_step(TRACE_L2, "port %u: link UP; it now takes part in forwarding and flooding",
                   (unsigned)port + 1u);
    } else {
        trace_step(TRACE_L2, "port %u: link DOWN; whatever was learned on it is stale, "
                   "flushing it", (unsigned)port + 1u);
        if (mac_table_flush_port(port) == 0)
            trace_detail("(nothing had been learned on this port)");
    }
}

bool switch_link_is_up(port_id_t port)
{
    if (port == PORT_CPU) return true;
    return port < SWITCH_SIZE && g_link_up[port];
}

/* Append ", text" style items to a bounded list string. */
static void list_add(char *buf, size_t cap, const char *item)
{
    size_t n = strlen(buf);
    if (n + 2 < cap) snprintf(buf + n, cap - n, "%s%s", n ? ", " : "", item);
}

static void deliver_to(port_id_t port, vlan_id_t vlan, const eth_frame_t *f)
{
    if (g_deliver) g_deliver(port, vlan, f);
}

/* Flood: every link-up VLAN member except the ingress, plus CPU if a member.
 * Also explains, port by port, who was left out and why. */
static void flood(port_id_t ingress, vlan_id_t vlan, const eth_frame_t *f)
{
    char in_list[96] = "", item[64];
    port_id_t targets[SWITCH_SIZE + 1];
    unsigned ntargets = 0;

    /* Pass 1: who gets a copy. */
    for (unsigned p = 0; p < SWITCH_SIZE; p++) {
        if (p != ingress && vlan_get_port((port_id_t)p) == vlan && g_link_up[p]) {
            snprintf(item, sizeof item, "port %u", p + 1u);
            list_add(in_list, sizeof in_list, item);
            targets[ntargets++] = (port_id_t)p;
        }
    }
    if (vlan_cpu_is_member(vlan) && ingress != PORT_CPU) {
        list_add(in_list, sizeof in_list, "CPU (router)");
        targets[ntargets++] = PORT_CPU;
    }
    trace_detail("flooding to  : %s", in_list[0] ? in_list : "(nobody else is here)");

    /* Pass 2: who is left out, and the reason for each. */
    for (unsigned p = 0; p < SWITCH_SIZE; p++) {
        vlan_id_t pv = vlan_get_port((port_id_t)p);
        if (p == ingress)
            trace_detail("not sent to  : port %u, it is the ingress port", p + 1u);
        else if (pv == VLAN_NONE)
            trace_detail("not sent to  : port %u, it is in no VLAN", p + 1u);
        else if (pv != vlan)
            trace_detail("not sent to  : port %u, VLAN %u is a different broadcast domain",
                         p + 1u, (unsigned)pv);
        else if (!g_link_up[p])
            trace_detail("not sent to  : port %u, link is down", p + 1u);
    }
    if (vlan_cpu_is_member(vlan) && ingress == PORT_CPU)
        trace_detail("not sent to  : CPU, it is the ingress");

    for (unsigned i = 0; i < ntargets; i++) deliver_to(targets[i], vlan, f);
}

/* Shared decision logic. ingress is a front-panel port or PORT_CPU. */
static void forward(port_id_t ingress, vlan_id_t vlan, const eth_frame_t *f)
{
    char dst[MAC_STR_LEN], lbl[24];
    port_id_t out;

    mac_format(&f->dst, dst);

    if (mac_is_broadcast(&f->dst)) {
        trace_step(TRACE_L2, "forwarding: dst %s is the BROADCAST address -> flood VLAN %u",
                   dst, (unsigned)vlan);
        flood(ingress, vlan, f);
        return;
    }
    if (mac_is_multicast(&f->dst)) {
        trace_step(TRACE_L2, "forwarding: dst %s is a group (multicast) address -> flood "
                   "VLAN %u", dst, (unsigned)vlan);
        flood(ingress, vlan, f);
        return;
    }
    if (!mac_table_lookup(vlan, &f->dst, &out)) {
        trace_step(TRACE_L2, "forwarding: dst %s is not in the table for VLAN %u: UNKNOWN "
                   "UNICAST -> flood", dst, (unsigned)vlan);
        trace_detail("(the real owner will answer, and then we will learn it)");
        flood(ingress, vlan, f);
        return;
    }

    port_label(out, lbl);
    if (out == ingress) {
        trace_step(TRACE_L2, "forwarding: dst %s lives on %s, the port it came in on: same "
                   "segment, FILTERED (dropped)", dst, lbl);
        return;
    }
    if (!switch_link_is_up(out)) {
        trace_step(TRACE_L2, "forwarding: dst %s is on %s but its link is down: dropped",
                   dst, lbl);
        return;
    }
    trace_step(TRACE_L2, "forwarding: dst %s is KNOWN, on %s -> forward out %s only, "
               "no flooding", dst, lbl, lbl);
    deliver_to(out, vlan, f);
}

void switch_ingress(port_id_t ingress_port, const eth_frame_t *frame)
{
    char desc[FRAME_DESC_LEN], src[MAC_STR_LEN], dst[MAC_STR_LEN];
    vlan_id_t vlan;

    if (ingress_port >= SWITCH_SIZE) return;

    trace_step(TRACE_L2, "port %u rx: %s", (unsigned)ingress_port + 1u,
               frame_describe(frame, desc));
    trace_detail("Ethernet src %s -> dst %s", mac_format(&frame->src, src),
                 mac_format(&frame->dst, dst));

    if (!g_link_up[ingress_port]) {
        trace_detail("link is down: frame dropped");
        return;
    }
    vlan = vlan_get_port(ingress_port);
    if (vlan == VLAN_NONE) {
        trace_detail("port is not in any VLAN: frame dropped");
        return;
    }
    trace_detail("classify: untagged frame, port %u is an access port in VLAN %u (%s)",
                 (unsigned)ingress_port + 1u, (unsigned)vlan, vlan_name(vlan));

    mac_table_learn(vlan, &frame->src, ingress_port, platform_millis());
    forward(ingress_port, vlan, frame);
}

void switch_ingress_cpu(vlan_id_t vlan, const eth_frame_t *frame)
{
    char desc[FRAME_DESC_LEN], src[MAC_STR_LEN], dst[MAC_STR_LEN];

    trace_step(TRACE_L2, "CPU tx into VLAN %u (%s): %s", (unsigned)vlan,
               vlan_name(vlan), frame_describe(frame, desc));
    trace_detail("Ethernet src %s -> dst %s", mac_format(&frame->src, src),
                 mac_format(&frame->dst, dst));

    if (!vlan_exists(vlan)) {
        trace_detail("VLAN %u does not exist: frame dropped", (unsigned)vlan);
        return;
    }
    /* The router MAC is a static entry, so learning would change nothing; skip
     * it quietly rather than print a "static, not overridden" line per frame. */
    if (!mac_table_lookup(vlan, &frame->src, NULL))
        mac_table_learn(vlan, &frame->src, PORT_CPU, platform_millis());
    else
        trace_detail("source MAC is already a static entry (CPU): nothing to learn");

    forward(PORT_CPU, vlan, frame);
}

void switch_tick(uint32_t now_ms)
{
    mac_table_age(now_ms, MAC_AGING_MS);
}
