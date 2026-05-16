#include "sensor_manager.h"
#include "hal.h"

void sensor_read(sensor_reading_t *out) {
    hal_tc_reading_t tc1, tc2;
    hal_tc_read(&tc1, &tc2);

    out->tc1_c     = tc1.temp_c;
    out->tc2_c     = tc2.temp_c;
    out->tc1_fault = tc1.fault;
    out->tc2_fault = tc2.fault;
    out->any_fault = tc1.fault || tc2.fault;

    if (!tc1.fault && !tc2.fault)
        out->avg_c = (tc1.temp_c + tc2.temp_c) * 0.5f;
    else if (!tc1.fault)
        out->avg_c = tc1.temp_c;
    else if (!tc2.fault)
        out->avg_c = tc2.temp_c;
    else
        out->avg_c = 0.0f;
}
