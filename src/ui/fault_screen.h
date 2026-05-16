#pragma once
#include "../hal.h"

void fault_screen_draw(const char *fault_msg, float tc1_c, float tc2_c, float power);
void fault_screen_handle(hal_enc_event_t ev);
