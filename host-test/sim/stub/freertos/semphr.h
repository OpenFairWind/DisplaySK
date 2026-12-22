#pragma once
#include <stdio.h>
#include <stdlib.h>
typedef void *SemaphoreHandle_t;
/* Test hook: runs once on the next give, i.e. at the moment another task
   (the Signal K client) could take the mutex. sim.c defines it. */
extern void (*sim_on_give)(void);
/* The firmware's mutex is not recursive: taking it twice stops the display for good
   (the only task here is LVGL's), so that fails the run. */
extern int sim_mutex_held;
static inline int xSemaphoreTake(SemaphoreHandle_t s, uint32_t t)
{
    (void)s; (void)t;
    if (sim_mutex_held) { fflush(stdout); fprintf(stderr, "FAIL: deadlock: the layout mutex is taken while it is held\n"); abort(); }
    sim_mutex_held = 1;
    return 1;
}
static inline int xSemaphoreGive(SemaphoreHandle_t s)
{
    (void)s;
    sim_mutex_held = 0;
    if (sim_on_give) { void (*f)(void) = sim_on_give; sim_on_give = 0; f(); }
    return 1;
}
