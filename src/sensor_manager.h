#pragma once
#include <stdbool.h>

typedef struct {
    float avg_c;      /* averaged TC1+TC2 (or whichever is valid) */
    float tc1_c;
    float tc2_c;
    bool  tc1_fault;
    bool  tc2_fault;
    bool  any_fault;
} sensor_reading_t;

void sensor_read(sensor_reading_t *out);
