#pragma once
#include "../hal.h"

void idle_screen_draw(float tc1_c, float tc2_c, int selected_profile, int profile_count);
void idle_screen_handle(hal_enc_event_t ev);
