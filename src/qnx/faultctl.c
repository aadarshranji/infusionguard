/* faultctl.c - operator / fault-injection command line tool.
 *
 *   faultctl occlusion|air|stuck|runaway|slip   inject a pump fault (devctl INJECT_FAULT)
 *   faultctl hang | resume                      SIGSTOP / SIGCONT the flow controller
 *   faultctl reset                              clear faults, re-arm safetyd
 *   faultctl ack                                acknowledge all alarms
 *   faultctl status                             pump + safety + alarm summary
 *   faultctl state                              machine-readable key=value line
 *   faultctl watch                              live console view (Ctrl+C to quit)
 */
#include "../platform/ig_os.h"
#include "../platform/ig_log.h"
#include "../platform/ig_proto.h"
#include "../platform/ig_client.h"
#include "../platform/pump_dev.h"
#include "../core/safety_rules.h"
#include <stdio.h>
#include <string.h>

static int show(int machine)
{
    pump_state_t s;
    ig_safety_reply_t sf;
    ig_alarm_reply_t al;
    memset(&sf, 0, sizeof sf);
    memset(&al, 0, sizeof al);
    al.top = -1;
    pumpdev_t *pd = pumpdev_open();
    if (!pd || pumpdev_get_state(pd, &s) != 0) { printf("pump not reachable\n"); return 1; }
    pumpdev_close(pd);
    int have_sf = ig_safety_query(&sf) == 0;
    int have_al = ig_alarm_query(&al) == 0;
    const char *top = al.top >= 0 ? alarm_name((alarm_id_t)al.top) : "NONE";
    if (machine) {
        printf("flow=%.2f pressure=%.1f volume=%.4f motor=%.1f estop=%u faults=%u air=%u "
               "tripped=%d reason=%s fault_to_stop_ms=%.1f trips=%u hb=%u max_tick_late_ms=%.2f "
               "alarm=%s alarm_state=%s sounding=%d\n",
               s.flow_meas_mlh, s.pressure_mmhg, s.volume_ml, s.motor_rate_sps, s.estop, s.faults, s.air,
               have_sf ? sf.tripped : -1, have_sf ? safety_reason_name((safety_reason_t)sf.reason) : "NA",
               sf.last_fault_to_stop_ms, sf.trips, sf.hb_count, sf.max_tick_late_ms, top,
               al.top >= 0 ? alarm_state_name(al.table.state[al.top]) : "inactive", al.sounding);
        return 0;
    }
    char text[320];
    pump_format_text(&s, text, sizeof text);
    printf("PUMP    %s", text);
    if (have_sf)
        printf("SAFETY  %s trips=%u last=%s fault->stop=%.1f ms heartbeats=%u worst tick lateness=%.2f ms\n",
               sf.tripped ? "TRIPPED (pump held stopped)" : "armed", sf.trips,
               safety_reason_name((safety_reason_t)sf.reason), sf.last_fault_to_stop_ms,
               sf.hb_count, sf.max_tick_late_ms);
    else
        printf("SAFETY  not reachable\n");
    if (have_al) {
        printf("ALARM   %s%s\n", top, al.sounding ? "  (sounding)" : "");
        for (int i = 0; i < AL_COUNT; i++)
            if (al.table.state[i] != AS_INACTIVE)
                printf("        - %-18s %-6s %s\n", alarm_name((alarm_id_t)i),
                       alarm_prio_name(alarm_priority((alarm_id_t)i)), alarm_state_name(al.table.state[i]));
    } else {
        printf("ALARM   alarmd not reachable\n");
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: faultctl <%s | status | state | watch>\n", ig_action_list());
        return 2;
    }
    ig_log_init("faultctl");
    const char *a = argv[1];
    if (strcmp(a, "status") == 0) return show(0);
    if (strcmp(a, "state") == 0) return show(1);
    if (strcmp(a, "watch") == 0) {
        for (;;) {
            printf("\033[H\033[2J InfusionGuard (teaching simulation, not a medical device)\n\n");
            show(0);
            fflush(stdout);
            ig_sleep_ms(250);
        }
    }
    char msg[200];
    int rc = ig_action("faultctl", a, msg, sizeof msg);
    printf("%s\n", msg);
    return rc == 0 ? 0 : 1;
}
