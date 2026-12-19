#pragma once
typedef void *SemaphoreHandle_t;
/* Test hook: runs once on the next give, i.e. at the moment another task
   (the Signal K client) could take the mutex. sim.c defines it. */
extern void (*sim_on_give)(void);
static inline int xSemaphoreTake(SemaphoreHandle_t s, uint32_t t) { (void)s; (void)t; return 1; }
static inline int xSemaphoreGive(SemaphoreHandle_t s)
{
    (void)s;
    if (sim_on_give) { void (*f)(void) = sim_on_give; sim_on_give = 0; f(); }
    return 1;
}
