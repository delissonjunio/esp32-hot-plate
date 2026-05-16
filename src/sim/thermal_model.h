#pragma once
#include <stdint.h>
#include <stdbool.h>

/* First-order lumped thermal model of the hot plate.
 *
 *   dT/dt = (P_in - P_loss) / thermal_mass
 *
 *   P_in   = ssr_duty * heater_max_watts
 *   P_loss = (T - T_ambient) * thermal_conductance
 *
 * Two thermocouples are modelled with a small fixed offset so they
 * don't read identically (simulates placement variation).
 */

typedef struct {
    /* state */
    float plate_temp_c;    /* true plate temperature */

    /* physical params (configurable for experimentation) */
    float heater_max_w;    /* total heater power: 3×300W = 900W */
    float thermal_mass;    /* J/°C  — plate + heater thermal capacity */
    float conductance;     /* W/°C  — heat loss to environment */
    float ambient_c;       /* ambient temperature */

    /* sensor offsets (fixed noise) */
    float tc1_offset_c;
    float tc2_offset_c;

    /* derived outputs */
    float tc1_c;
    float tc2_c;
} thermal_model_t;

void thermal_model_init(thermal_model_t *m);

/* Advance model by dt_s seconds with heater at ssr_duty (0–1) and
 * fan at fan_pct (0–100, accelerates cooling). */
void thermal_model_step(thermal_model_t *m, float dt_s,
                         float ssr_duty, uint8_t fan_pct);
