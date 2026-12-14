/* test_alarm_fsm.c - latching and acknowledge behaviour. */
#include "tinytest.h"
#include "../src/core/alarm_fsm.h"
#include <string.h>

int main(void)
{
    alarm_table_t t;
    alarm_init(&t);
    CHECK(alarm_top(&t) == -1);
    CHECK(!alarm_sounding(&t));

    /* raise -> ACTIVE, second raise is no change */
    alarm_change_t c = alarm_raise(&t, AL_OCCLUSION, 1);
    CHECK(c.changed && c.from == AS_INACTIVE && c.to == AS_ACTIVE);
    CHECK(!alarm_raise(&t, AL_OCCLUSION, 2).changed);
    CHECK(alarm_top(&t) == AL_OCCLUSION && alarm_sounding(&t));

    /* high priority latches: clear without ack -> LATCHED, still sounding */
    c = alarm_clear(&t, AL_OCCLUSION, 3);
    CHECK(c.changed && c.to == AS_LATCHED);
    CHECK(alarm_sounding(&t) && alarm_top(&t) == AL_OCCLUSION);
    /* ack on latched -> INACTIVE */
    c = alarm_ack(&t, AL_OCCLUSION, 4);
    CHECK(c.changed && c.to == AS_INACTIVE);
    CHECK(alarm_top(&t) == -1);

    /* ack while active -> ACKED (silenced), clear -> INACTIVE */
    alarm_raise(&t, AL_AIR, 5);
    CHECK(alarm_ack(&t, AL_AIR, 6).to == AS_ACKED);
    CHECK(!alarm_sounding(&t));
    CHECK(alarm_top(&t) == AL_AIR);           /* still shown, just silenced */
    CHECK(alarm_clear(&t, AL_AIR, 7).to == AS_INACTIVE);

    /* low priority does not latch */
    alarm_raise(&t, AL_INFUSION_COMPLETE, 8);
    CHECK(alarm_clear(&t, AL_INFUSION_COMPLETE, 9).to == AS_INACTIVE);

    /* latched then raised again -> ACTIVE, raise count increments */
    alarm_raise(&t, AL_HEARTBEAT_LOST, 10);
    alarm_clear(&t, AL_HEARTBEAT_LOST, 11);
    CHECK(t.state[AL_HEARTBEAT_LOST] == AS_LATCHED);
    CHECK(alarm_raise(&t, AL_HEARTBEAT_LOST, 12).to == AS_ACTIVE);
    CHECK(t.raise_count[AL_HEARTBEAT_LOST] == 2);
    CHECK(t.since_ns[AL_HEARTBEAT_LOST] == 12);

    /* priority ordering: high beats medium beats low; unacked beats acked */
    alarm_init(&t);
    alarm_raise(&t, AL_INFUSION_COMPLETE, 1);
    alarm_raise(&t, AL_AUDIT_FAULT, 1);
    CHECK(alarm_top(&t) == AL_AUDIT_FAULT);
    alarm_raise(&t, AL_IMPLAUSIBLE, 1);
    CHECK(alarm_top(&t) == AL_IMPLAUSIBLE);
    alarm_raise(&t, AL_OCCLUSION, 1);
    alarm_ack(&t, AL_IMPLAUSIBLE, 2);
    CHECK(alarm_top(&t) == AL_OCCLUSION);

    /* ack_all counts changes */
    CHECK(alarm_ack_all(&t, 3) == 3);         /* occlusion, audit, complete (implausible already acked) */
    CHECK(!alarm_sounding(&t));

    /* invalid ids are ignored */
    CHECK(!alarm_raise(&t, (alarm_id_t)99, 1).changed);
    CHECK(strcmp(alarm_name(AL_AIR), "AIR_IN_LINE") == 0);
    CHECK(alarm_priority(AL_INFUSION_COMPLETE) == AP_LOW && alarm_latches(AL_OCCLUSION));
    TT_DONE("test_alarm_fsm");
}
