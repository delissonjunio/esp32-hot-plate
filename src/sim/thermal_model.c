#include "thermal_model.h"
#include <math.h>

void thermal_model_init(thermal_model_t *m) {
    m->plate_temp_c  = 25.0f;
    m->heater_max_w  = 900.0f;  /* 3 × 300 W */
    m->thermal_mass  = 450.0f;  /* J/°C — aluminium plate + heater mass */
    m->conductance   = 1.8f;    /* W/°C — natural convection + conduction */
    m->ambient_c     = 25.0f;
    m->tc1_offset_c  =  0.5f;
    m->tc2_offset_c  = -0.3f;
    m->tc1_c         = m->plate_temp_c + m->tc1_offset_c;
    m->tc2_c         = m->plate_temp_c + m->tc2_offset_c;
}

void thermal_model_step(thermal_model_t *m, float dt_s,
                         float ssr_duty, uint8_t fan_pct) {
    float p_in   = ssr_duty * m->heater_max_w;
    /* Fan increases conductance proportionally (max ~3× at 100%) */
    float g_eff  = m->conductance * (1.0f + (fan_pct / 100.0f) * 2.5f);
    float p_loss = (m->plate_temp_c - m->ambient_c) * g_eff;
    float dT     = (p_in - p_loss) / m->thermal_mass * dt_s;
    m->plate_temp_c += dT;

    m->tc1_c = m->plate_temp_c + m->tc1_offset_c;
    m->tc2_c = m->plate_temp_c + m->tc2_offset_c;
}
