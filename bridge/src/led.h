/* Status LED. GPL-3.0-or-later. */
#pragma once

/* A short blip every 2 s: no Ethernet link; slow blink: no IP address; double
 * blink: no C5; solid: ready; fast flicker: a client (RotorHazard) is
 * connected and owns the link. */
void led_start(void);
/* What the LED shows: "no_link", "no_ip", "no_c5", "ready", "bridging". */
const char *led_state(void);
