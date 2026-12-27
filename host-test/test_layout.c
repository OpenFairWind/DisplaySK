/* Host test for layout.c. After ./sim/run.sh has fetched cJSON:
   gcc -I../firmware/main -Isim/.build/cJSON test_layout.c ../firmware/main/layout.c sim/.build/cJSON/cJSON.c -lm && ./a.out */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "layout.h"

#define D2R(x) ((x) / 57.29577951308232)
static layout_t L;

static char *slurp(const char *fn)
{
    FILE *f = fopen(fn, "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *s = malloc(n + 1);
    assert(fread(s, 1, n, f) == (size_t)n);
    s[n] = 0;
    fclose(f);
    return s;
}

static const char *fmt(unit_t u, int dec, double si)
{
    static char s[32];
    unit_format(u, dec, si, s, sizeof s);
    return s;
}

static layout_t *parse(const char *widgets)
{
    static layout_t M;
    static char json[8192];
    char err[80];
    snprintf(json, sizeof json, "{\"v\":2,\"w\":1280,\"h\":720,\"stale\":5,\"pages\":[{\"id\":\"a\",\"widgets\":[%s]}]}", widgets);
    cJSON *j = cJSON_Parse(json);
    assert(j && layout_parse(&M, j, err, sizeof err));
    cJSON_Delete(j);
    return &M;
}
static int setj(layout_t *M, const char *path, const char *json, int64_t t)
{
    cJSON *v = cJSON_Parse(json);
    assert(v);
    int n = layout_set_json(M, path, v, t);
    cJSON_Delete(v);
    return n;
}

/* the drawn widgets (0.5.0): their keys, objects from Signal K, zones, graphs, timer, texts */
/* the same cases as test.js pilotState() */
static void test_pilot(void)
{
    layout_t *M = parse("{\"id\":\"ap\",\"t\":\"autopilot\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"steering.autopilot.state\",\"p\":[\"steering.autopilot.target\",\"steering.autopilot.target.h\",\"steering.autopilot.target.w\",\"steering.autopilot.mode\",\"steering.autopilot.engaged\",\"hdg\"],"
                        "\"opts\":[\"Auto\",\"Wind\"],\"vals\":[\"auto\",\"wind\"],\"tacks\":true},"
                        "{\"id\":\"bare\",\"t\":\"autopilot\",\"x\":0,\"y\":0,\"w\":9,\"h\":9},"
                        "{\"id\":\"nop\",\"t\":\"autopilot\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"opts\":[\"A\"],\"vals\":[\"a\"]}");
    lpilot_t p;
    assert(M->nwidgets == 2 && M->wd[0].tacks && !M->wd[1].tacks);
    layout_pilot(M, &M->wd[1], 1000, &p);                     /* no paths at all */
    assert(!p.known && !p.engaged && !p.has_num && !strcmp(p.name, "--"));
    const lwidget_t *w = &M->wd[0];
    layout_pilot(M, w, 1000, &p);
    assert(!p.known && !p.engaged && !p.has_num && !strcmp(p.name, "--") && p.opt == -1);
    assert(layout_path_every(M, M->wd[0].path) && layout_path_every(M, M->wd[0].extra[PX_TGT]) && !layout_path_every(M, M->wd[0].extra[PX_HEAD]));
    setj(M, "steering.autopilot.state", "\"auto\"", 1000); setj(M, "steering.autopilot.target", "1", 1000); setj(M, "steering.autopilot.target.h", "2", 1000);
    layout_pilot(M, w, 1000, &p);
    assert(p.known && p.engaged && p.fresh && p.opt == 0 && !p.wind && p.num == 2 && p.num_fresh && !strcmp(p.name, "AUTO"));
    setj(M, "steering.autopilot.target", "1.5", 8000);                                 /* the other target is stale: the fresh one */
    layout_pilot(M, w, 8000, &p);
    assert(p.engaged && !p.fresh && p.num == 1.5 && p.num_fresh && !strcmp(p.name, "AUTO"));
    layout_pilot(M, w, 90000, &p);                             /* all old: the last known, not fresh */
    assert(p.engaged && !p.fresh && p.has_num && !p.num_fresh);
    setj(M, "steering.autopilot.state", "\"wind\"", 90000);
    layout_pilot(M, w, 90000, &p);
    assert(p.opt == 1 && p.wind && p.num == 1.5 && !strcmp(p.name, "WIND"));
    setj(M, "steering.autopilot.target.w", "-0.6", 90000);
    layout_pilot(M, w, 90000, &p);
    assert(p.num == -0.6);
    setj(M, "steering.autopilot.state", "\"standby\"", 90000); setj(M, "steering.autopilot.engaged", "true", 90000); setj(M, "hdg", "3", 90000);
    layout_pilot(M, w, 90000, &p);
    assert(p.known && !p.engaged && p.num == 3 && !strcmp(p.name, "STANDBY"));
    layout_pilot(M, w, 99000, &p);
    assert(!p.has_num);                                        /* an old heading is not shown */
    setj(M, "steering.autopilot.state", "\"enabled\"", 99000); setj(M, "steering.autopilot.mode", "\"wind\"", 99000);
    layout_pilot(M, w, 99000, &p);
    assert(p.engaged && p.opt == 1 && p.wind);
    setj(M, "steering.autopilot.mode", "\"gps\"", 99000);
    layout_pilot(M, w, 99000, &p);
    assert(p.engaged && p.opt == -1 && !strcmp(p.name, "GPS"));
    setj(M, "steering.autopilot.state", "null", 99000); setj(M, "steering.autopilot.engaged", "false", 99000);
    layout_pilot(M, w, 99000, &p);
    assert(p.known && !p.engaged);
    setj(M, "steering.autopilot.engaged", "null", 99000);
    layout_pilot(M, w, 99000, &p);
    assert(!p.known && !p.engaged);
    setj(M, "steering.autopilot.state", "\"auto\"", 99000); setj(M, "steering.autopilot.target.h", "1e999", 99000); layout_set_path(M, "steering.autopilot.target.h", V_NUM, NAN, NULL, 99000);
    layout_pilot(M, w, 99000, &p);
    assert(!p.num_fresh || isfinite(p.num));
    cJSON *txt = cJSON_CreateString("Refused");
    assert(layout_command(M, "ap", "text", txt) && !strcmp(M->wd[0].text, "Refused"));
    cJSON_Delete(txt);
}

static void test_widgets(void)
{
    char s[64], d[64], obj[L_PATH];
    double si;
    layout_t *M = parse(
        "{\"id\":\"pos\",\"t\":\"position\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"navigation.position.latitude\",\"p\":[\"navigation.position.longitude\"]},"
        "{\"id\":\"w\",\"t\":\"wind\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"a\",\"p\":[\"\",\"b\",5,null,\"x\",\"y\",\"z\"],\"tack\":400},"
        "{\"id\":\"v\",\"t\":\"value\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"depth\",\"unit\":\"m\",\"minmax\":true,\"mins\":2,"
          "\"zones\":[[null,3,\"alarm\"],[3,5,\"warn\"],[5,null,\"odd\"],7,[1e999,\"a\",\"nominal\"]]},"
        "{\"id\":\"al\",\"t\":\"alert\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"notifications.bilge.state\",\"p\":[\"notifications.bilge.message\"]},"
        "{\"id\":\"s\",\"t\":\"select\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"mode\",\"opts\":[\"Off\",\"On\",\"Eco\",\"Yes\"],\"vals\":[\"0\",\"1\",\"eco\",\"true\"]},"
        "{\"id\":\"bad\",\"t\":\"select\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"mode\",\"opts\":\"no\"},"
        "{\"id\":\"t\",\"t\":\"timer\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"mins\":-4},"
        "{\"id\":\"g\",\"t\":\"graph\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"twd\",\"unit\":\"bearing\",\"min\":5,\"mins\":2}");
    assert(M->nwidgets == 7 && layout_find_widget(M, "bad") < 0);   /* a select with no options is skipped */
    lwidget_t *w = &M->wd[layout_find_widget(M, "w")], *v = &M->wd[layout_find_widget(M, "v")], *t = &M->wd[layout_find_widget(M, "t")];
    lwidget_t *g = &M->wd[layout_find_widget(M, "g")], *sl = &M->wd[layout_find_widget(M, "s")], *al = &M->wd[layout_find_widget(M, "al")];
    assert(w->extra[PX_AWS] == -1 && w->extra[PX_TWA] >= 0 && w->extra[PX_TWS] == -1 && w->extra[PX_HDG] == -1 && w->tack == 0);
    assert(v->nzones == 3 && v->hist >= 0 && g->hist >= 0 && g->min == 0 && g->max == 0);   /* one end only: automatic scale */

    /* objects: the paths to subscribe to, members, null */
    assert(layout_object_path("navigation.position.latitude", obj, sizeof obj) && !strcmp(obj, "navigation.position"));
    assert(layout_object_path("notifications.a.b.message", obj, sizeof obj) && !strcmp(obj, "notifications.a.b"));
    assert(!layout_object_path("electrical.switches.a.state", obj, sizeof obj) && !layout_object_path("notifications.state", obj, sizeof obj));
    assert(!layout_object_path("roll", obj, sizeof obj) && !layout_object_path("", obj, sizeof obj) && !layout_object_path("a.b.roll", obj, 3));
    assert(setj(M, "navigation.position", "{\"latitude\":40.5,\"longitude\":-14.25,\"altitude\":3,\"x\":{\"y\":1}}", 1000) == 2);
    assert(layout_path_num(M, M->wd[0].path, 1000, &si) && si == 40.5);
    assert(layout_path_num(M, M->wd[0].extra[PX_LON], 1000, &si) && si == -14.25);
    assert(!layout_path_num(M, M->wd[0].path, 7000, &si) && !layout_path_num(M, -1, 0, &si));   /* stale; not set */
    setj(M, "navigation.position", "{\"latitude\":null}", 1200);
    assert(!layout_path_num(M, M->wd[0].path, 1200, &si) && layout_path_num(M, M->wd[0].extra[PX_LON], 1200, &si));

    /* alerts: unknown until something comes, cleared by null */
    assert(layout_alert_level(M, al->path) == -1);
    setj(M, "notifications.bilge", "{\"state\":\"alarm\",\"message\":\"Water\",\"method\":[\"visual\"]}", 1000);
    assert(layout_alert_level(M, al->path) == Z_ALARM && !strcmp(M->paths[al->extra[PX_MSG]].str, "Water"));
    setj(M, "notifications.bilge", "{\"state\":\"warn\"}", 1000);
    assert(layout_alert_level(M, al->path) == Z_WARN);
    setj(M, "notifications.bilge", "null", 1000);
    assert(layout_alert_level(M, al->path) == Z_NONE);
    setj(M, "notifications.bilge", "{\"state\":\"?\"}", 1000);
    assert(layout_alert_level(M, al->path) == -1);

    /* select */
    assert(layout_select_index(M, sl) == -1);
    setj(M, "mode", "1", 1000);      assert(layout_select_index(M, sl) == 1);
    setj(M, "mode", "\"eco\"", 1000); assert(layout_select_index(M, sl) == 2);
    setj(M, "mode", "false", 1000);  assert(layout_select_index(M, sl) == 0);
    setj(M, "mode", "7", 1000);      assert(layout_select_index(M, sl) == -1);

    /* null from one source must not wipe another source's value: it only gets old */
    setj(M, "mode", "1", 1000); setj(M, "mode", "null", 1100);
    assert(layout_select_index(M, sl) == 1 && layout_path_num(M, sl->path, 1100, &si));

    /* zones: the most severe one the value is in; open ends; ends count */
    assert(layout_zone(v, -50) == Z_ALARM && layout_zone(v, 3) == Z_ALARM && layout_zone(v, 4) == Z_WARN);
    assert(layout_zone(v, NAN) == Z_NONE && layout_zone(w, 1) == Z_NONE);

    /* a graph point a second (2 min / 120): means, gaps, and the ring keeps the newest */
    lhist_t *h = &M->hist[v->hist], *hg = &M->hist[g->hist];
    assert(h->step_ms == 1000);
    int64_t now = 100000;
    layout_tick(M, now);
    for (int i = 0; i < 10; i++) { now += 100; layout_set_path(M, "depth", V_NUM, i < 5 ? 2 : 4, NULL, now); layout_set_path(M, "twd", V_NUM, i % 2 ? 0.01 : 6.27, NULL, now); layout_tick(M, now); }
    assert(h->n == 1 && fabs(layout_hist_at(h, 0) - 3) < 0.01);
    assert(hg->n == 1 && layout_hist_at(hg, 0) < 1);         /* a direction: the last one, not a mean of 180 */
    assert(v->has_mm && v->vmin == 2 && v->vmax == 4);
    for (int i = 0; i < 20; i++) { now += 1000; layout_tick(M, now); }   /* no data: gaps, extremes stay */
    assert(h->n == 21 && isnan(layout_hist_at(h, 20)) && isnan(layout_hist_at(h, 99)) && isnan(layout_hist_at(h, -1)) && v->vmax == 4);
    layout_set_path(M, "depth", V_NUM, NAN, NULL, now); layout_tick(M, now + 1);
    layout_set_path(M, "depth", V_NUM, INFINITY, NULL, now); layout_tick(M, now + 2);
    assert(v->vmin == 2 && v->vmax == 4);
    for (int i = 0; i < 300; i++) { now += 1000; layout_set_path(M, "depth", V_NUM, i, NULL, now); layout_tick(M, now); }
    assert(h->n == L_HIST_N && layout_hist_at(h, L_HIST_N - 1) == 299 && layout_hist_at(h, 0) == 180);
    layout_tick(M, now + 3600000);                             /* an hour away: one gap, not 3600 */
    assert(h->n == L_HIST_N && h->next > now + 3600000);

    /* the timer */
    char c[16];
    assert(t->mins == 5 && layout_timer_ms(t, 77) == 300000);
    layout_timer_press(t, TM_STARTSTOP, 1000);
    assert(t->tm_run && layout_timer_ms(t, 11000) == 290000);
    layout_timer_press(t, TM_SYNC, 65000);                     /* 3:56 -> 4:00 */
    assert(layout_timer_ms(t, 65000) == 240000);
    layout_timer_press(t, TM_STARTSTOP, 66000);                /* pause */
    assert(!t->tm_run && layout_timer_ms(t, 999999) == 239000);
    layout_timer_press(t, TM_STARTSTOP, 70000);
    assert(layout_timer_ms(t, 70000 + 240000) == -1000);       /* started a second ago */
    layout_timer_press(t, TM_SYNC, 70000 + 240000);            /* does nothing after the start */
    assert(layout_timer_ms(t, 70000 + 240000) == -1000);
    layout_timer_text(239000, c, sizeof c); assert(!strcmp(c, "3:59"));
    layout_timer_text(1, c, sizeof c);      assert(!strcmp(c, "0:01"));
    layout_timer_text(0, c, sizeof c);      assert(!strcmp(c, "+0:00"));
    layout_timer_text(-61500, c, sizeof c); assert(!strcmp(c, "+1:01"));
    layout_timer_text(INT64_MIN / 2, c, sizeof c); assert(!strcmp(c, "+999:59"));

    /* a new layout keeps the graph, the extremes and the timer; other widgets start again */
    static layout_t old;
    old = *M;
    M = parse("{\"id\":\"t\",\"t\":\"timer\",\"x\":0,\"y\":0,\"w\":9,\"h\":9},"
              "{\"id\":\"g\",\"t\":\"graph\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"other\",\"unit\":\"bearing\",\"mins\":2},"
              "{\"id\":\"v\",\"t\":\"value\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"depth\",\"unit\":\"m\",\"minmax\":true,\"mins\":2}");
    layout_carry(M, &old);
    assert(M->wd[0].tm_run && layout_timer_ms(&M->wd[0], 70000) == 239000);
    assert(M->hist[M->wd[1].hist].n == 0);
    assert(M->hist[M->wd[2].hist].n == L_HIST_N && M->hist[M->wd[2].hist].widget == 2 && M->wd[2].vmax == 299);

    /* .reset */
    cJSON *one = cJSON_CreateNumber(1);
    assert(layout_command(M, "v", "reset", one) && !M->wd[2].has_mm && M->hist[M->wd[2].hist].n == 0);
    assert(layout_command(M, "t", "reset", one) && !M->wd[0].tm_run && layout_timer_ms(&M->wd[0], 5) == 300000);
    cJSON_Delete(one);

    /* more graphs than there is room for: values without one */
    static char many[8000];
    int n = 0;
    for (int i = 0; i < 20; i++) n += snprintf(many + n, sizeof many - n, "%s{\"id\":\"g%d\",\"t\":\"graph\",\"x\":0,\"y\":0,\"w\":9,\"h\":9,\"path\":\"p%d\"}", i ? "," : "", i, i);
    M = parse(many);
    assert(M->nwidgets == 20 && M->nhist == L_MAX_HIST && M->wd[19].hist == -1);
    layout_tick(M, 1);

    /* position and clock: the same texts as mdl.js (test.js) */
    layout_coord_text(40.853333, false, s, sizeof s);  assert(!strcmp(s, "40\xC2\xB0" "51.200'N"));
    layout_coord_text(-14.26812, true, s, sizeof s);   assert(!strcmp(s, "014\xC2\xB0" "16.087'W"));
    layout_coord_text(9.9999999, false, s, sizeof s);  assert(!strcmp(s, "10\xC2\xB0" "00.000'N"));
    layout_coord_text(91, false, s, sizeof s);         assert(!strcmp(s, "--"));
    layout_coord_text(NAN, true, s, sizeof s);         assert(!strcmp(s, "--"));
    assert(layout_clock_text("2026-12-31T23:30:05.123Z", 60, CF_TIME, s, sizeof s, d, sizeof d) && !strcmp(s, "00:30:05") && !strcmp(d, "1 Jan 2027"));
    assert(layout_clock_text("2028-03-01T00:10:00Z", -210, CF_HM, s, sizeof s, d, sizeof d) && !strcmp(s, "20:40") && !strcmp(d, "29 Feb 2028"));
    assert(!layout_clock_text("2026-13-01T00:00:00Z", 0, CF_HM, s, sizeof s, d, sizeof d));
    assert(!layout_clock_text("yesterday", 0, CF_HM, s, sizeof s, d, sizeof d) && !layout_clock_text(NULL, 0, CF_HM, s, sizeof s, d, sizeof d));
}

/* 0.6.0: switches, tanks, drawings; the same cases as test.js */
static void test_panel(void)
{
#define BOX "\"x\":0,\"y\":0,\"w\":300,\"h\":100"
    layout_t *M = parse("{\"id\":\"s\",\"t\":\"switch\"," BOX ",\"path\":\"s.state\",\"ev\":[\"change\"]},"
        "{\"id\":\"c\",\"t\":\"switch\"," BOX ",\"path\":\"c.color\",\"opts\":[\"White\",\"Red\"],\"vals\":[\"white\",\"red\"],\"swatch\":true,\"ev\":[\"change\"]},"
        "{\"id\":\"d\",\"t\":\"dimmer\"," BOX ",\"path\":\"d.dimmingLevel\",\"p\":[\"d.state\"],\"vert\":true,\"ev\":[\"change\",\"switch\"]},"
        "{\"id\":\"st\",\"t\":\"stepper\"," BOX ",\"path\":\"a.limit\",\"unit\":\"A\",\"dec\":0,\"step\":2,\"min\":4,\"max\":16},"
        "{\"id\":\"k\",\"t\":\"card\"," BOX ",\"path\":\"a.v\",\"p\":[\"a.p\"],\"units\":[\"V\",\"W\"],\"decs\":[0,1]},"
        "{\"id\":\"f\",\"t\":\"flow\"," BOX ",\"path\":\"a.i\",\"dir\":\"up\",\"idle\":0.5},"
        "{\"id\":\"t\",\"t\":\"tank\"," BOX ",\"path\":\"t.currentLevel\",\"p\":[\"t.capacity\"],\"since\":true},"
        "{\"id\":\"t2\",\"t\":\"tank\"," BOX ",\"path\":\"t.currentLevel\",\"cap\":200},"
        "{\"id\":\"tb\",\"t\":\"tabs\"," BOX ",\"pages\":[0,3,-1,99]},"
        "{\"id\":\"b\",\"t\":\"boat\"," BOX ",\"plan\":\"nope\"}");
    assert(M->nwidgets == 9 && layout_find_widget(M, "b") < 0);   /* no such drawing: left out */
    lwidget_t *w = M->wd;
    assert(w[0].type == WT_SWITCH && w[1].swatch && w[2].type == WT_DIMMER && w[2].vert && w[3].step == 2 && w[4].nrows == 2);
    assert(w[4].runit[0] == U_V && w[4].runit[1] == U_W && w[4].rdec[1] == 1 && w[5].dir == DIR_UP && w[5].idle == 0.5f && w[7].cap == 200);
    assert(w[8].tabs == 1);   /* only pages that exist */
    /* every change of a control at once, of a measured value only the newest */
    assert(layout_path_every(M, w[0].path) && layout_path_every(M, w[2].path) && layout_path_every(M, w[2].extra[0]) && layout_path_every(M, w[3].path));
    assert(!layout_path_every(M, w[4].path) && !layout_path_every(M, w[5].path) && !layout_path_every(M, w[6].path) && !layout_path_every(M, w[6].extra[0]));
    /* a switch is never stale; objects and text count as mdl.js switchState() says */
    assert(layout_switch(M, &w[0], w[0].path) == -1);
    setj(M, "s.state", "true", 1);
    assert(layout_switch(M, &w[0], w[0].path) == 1 && layout_switch(M, &w[0], w[0].path) == 1);
    const char *off[] = { "false", "0", "\"off\"", "\"OFF\"", "\"0\"", "\"standby\"" }, *on[] = { "1", "\"on\"", "0.4", "\"charge\"" };
    for (int i = 0; i < 6; i++) { setj(M, "s.state", off[i], 2); assert(layout_switch(M, &w[0], w[0].path) == 0); }
    for (int i = 0; i < 4; i++) { setj(M, "s.state", on[i], 2); assert(layout_switch(M, &w[0], w[0].path) == 1); }
    setj(M, "c.color", "\"red\"", 1);   assert(layout_switch(M, &w[1], w[1].path) == 1);
    setj(M, "c.color", "\"white\"", 1); assert(layout_switch(M, &w[1], w[1].path) == 0);
    setj(M, "c.color", "\"blue\"", 1);  assert(layout_switch(M, &w[1], w[1].path) == -1);
    /* steps: on their grid, inside the limits */
    assert(layout_step(&w[3], 10, 1) == 12 && layout_step(&w[3], 9.5, 1) == 10 && layout_step(&w[3], 9.5, -1) == 8);
    assert(layout_step(&w[3], 16, 1) == 16 && layout_step(&w[3], 4, -1) == 4 && layout_step(&w[3], 400, 1) == 16);
    assert(isfinite(layout_step(&w[3], NAN, 1)) || isnan(layout_step(&w[3], NAN, 1)));   /* returns */
    /* a tank: litres from its capacity path or its own; the change since the start, and reset */
    double v;
    assert(layout_tank_litres(M, &w[6]) == 0 && layout_tank_litres(M, &w[7]) == 200);
    setj(M, "t.capacity", "0.136", 1);
    assert(fabs(layout_tank_litres(M, &w[6]) - 136) < 1e-9);
    assert(!layout_since(M, &w[6], 1000, &v));
    setj(M, "t.currentLevel", "0.8", 1000);
    layout_tick(M, 1000);
    setj(M, "t.currentLevel", "0.5", 2000);
    layout_tick(M, 2000);
    assert(layout_since(M, &w[6], 2000, &v) && fabs(v + 0.3) < 1e-6 && !layout_since(M, &w[7], 2000, &v));
    cJSON *one = cJSON_CreateNumber(1);
    assert(layout_command(M, "t", "reset", one));
    cJSON_Delete(one);
    layout_tick(M, 2100);
    assert(layout_since(M, &w[6], 2100, &v) && fabs(v) < 1e-6);

    /* the demo boat: its drawings, as the compiler made them */
    if (fopen("sim/.build/x362.json", "rb")) {
        char err[80], *json = slurp("sim/.build/x362.json");
        cJSON *j = cJSON_Parse(json);
        assert(layout_parse(M, j, err, sizeof err));
        assert(M->npages == 4 && M->nplans == 2 && M->nshapes > 30 && M->nshapes <= L_MAX_SHAPES && M->npoints <= L_MAX_POINTS);
        assert(M->wd[layout_find_widget(M, "side1")].plan == 0 && M->wd[layout_find_widget(M, "tabs1")].tabs == 0xF);
        int lit = 0;
        for (int i = 0; i < M->nshapes; i++) { assert(M->shapes[i].first + M->shapes[i].n <= M->npoints); lit += M->shapes[i].state >= 0; }
        assert(lit > 10);
        cJSON_Delete(j);
        free(json);
    }
    /* hostile drawings: skipped or cut, never past the arrays */
    static char big[400000];
    int k = snprintf(big, sizeof big, "{\"v\":2,\"w\":1280,\"h\":720,\"pages\":[{\"id\":\"a\",\"widgets\":[{\"id\":\"b\",\"t\":\"boat\"," BOX ",\"plan\":\"p\"}]}],"
                         "\"plans\":[7,{\"id\":\"q\"},{\"id\":\"p\",\"w\":0,\"h\":-4,\"shapes\":[null,{\"k\":\"blob\"},{\"k\":\"poly\",\"pts\":[1]},{\"k\":\"line\",\"pts\":[1,2,\"x\",4],\"s\":7}");
    for (int i = 0; i < 300; i++) {
        k += snprintf(big + k, sizeof big - k, ",{\"k\":\"poly\",\"s\":\"1\",\"pts\":[1e9,-1e9");
        for (int q = 0; q < 70; q++) k += snprintf(big + k, sizeof big - k, ",%d,2", q);
        k += snprintf(big + k, sizeof big - k, "]}");
    }
    snprintf(big + k, sizeof big - k, "]},{\"id\":\"r\"},{\"id\":\"s\"},{\"id\":\"t\"},{\"id\":\"u\"}]}");
    cJSON *j = cJSON_Parse(big);
    char err[80];
    assert(j);
    if (layout_parse(M, j, err, sizeof err)) assert(M->nplans <= L_MAX_PLANS && M->nshapes <= L_MAX_SHAPES && M->npoints <= L_MAX_POINTS);
    cJSON_Delete(j);
#undef BOX
}

int main(void)
{
    /* units */
    assert(!strcmp(fmt(U_KN, 1, 3.0), "5.8"));
    assert(!strcmp(fmt(U_ANGLE, 0, D2R(-42)), "42\xC2\xB0P"));
    assert(!strcmp(fmt(U_ANGLE, 0, D2R(200)), "160\xC2\xB0P"));
    assert(!strcmp(fmt(U_ANGLE, 0, D2R(180)), "180\xC2\xB0"));
    assert(!strcmp(fmt(U_BEARING, 0, D2R(359.7)), "0\xC2\xB0"));
    assert(!strcmp(fmt(U_C, 1, 293.15), "20.0"));
    assert(!strcmp(fmt(U_RAW, 1, -0.01), "0.0"));
    assert(!strcmp(fmt(U_W, 0, 840.4), "840") && !strcmp(fmt(U_L, 0, 0.136), "136"));
    assert(fabs(unit_to_display(U_ANGLE, D2R(-30)) + 30) < 1e-9);
    /* hostile values from a delta: must return (no hang) and show "--" */
    assert(strstr(fmt(U_ANGLE, 0, 1e20), "\xC2\xB0"));   /* nonsense, but it returns */
    assert(!strcmp(fmt(U_ANGLE, 0, -INFINITY), "--"));
    assert(!strcmp(fmt(U_BEARING, 0, NAN), "--"));
    assert(!strcmp(fmt(U_KN, 1, INFINITY), "--"));
    assert(!strcmp(fmt(U_ANGLE, 0, D2R(-42 - 3600)), "42\xC2\xB0P"));   /* large but sane: still wraps */
    assert(!strcmp(fmt(U_ANGLE, 0, D2R(540)), "180\xC2\xB0"));
    assert(fabs(unit_to_display(U_ANGLE, D2R(181)) + 179) < 1e-9);
    for (int u = U_RAW; u <= U_L; u++) {
        if (u == U_ANGLE || u == U_BEARING) continue;
        assert(fabs(unit_to_si(u, unit_to_display(u, 12.5)) - 12.5) < 1e-9);
    }

    /* default layout */
    layout_default(&L);
    assert(L.npages == 1 && L.nwidgets == 4 && L.npaths == 4);
    assert(L.wd[0].sep && !L.wd[3].sep && L.wd[3].y == 960);

    /* example layout compiled by the plugin */
    char *json = slurp("example_layout.json");
    cJSON *j = cJSON_Parse(json);
    char err[80];
    assert(layout_parse(&L, j, err, sizeof err));
    assert(L.npages == 4);
    assert(!strcmp(L.pages[3].id, "boat") && L.pages[3].count == 8);
    int awa = layout_find_widget(&L, "awa");
    assert(L.wd[awa].type == WT_DIAL && L.wd[awa].sweep == 360 && L.wd[awa].rot == 90 && !L.wd[awa].labels);
    assert(L.wd[awa].min == -180 && L.wd[awa].max == 180);
    int back = layout_find_widget(&L, "back");
    assert(L.wd[back].goto_page == 0 && (L.wd[back].events & EV_CLICK));
    int horn = layout_find_widget(&L, "horn");
    assert(L.wd[horn].events == (EV_PRESS | EV_RELEASE));
    int navl = layout_find_widget(&L, "navl");
    assert(L.wd[navl].state >= 0 && L.wd[navl].bg.slot == C_NONE);
    int soc = layout_find_widget(&L, "soc");
    assert(L.wd[soc].bg.slot == C_PANEL && L.wd[soc].radius == 16);
    int bilge = layout_find_widget(&L, "bilge");
    assert(L.wd[bilge].oncolor.slot == C_PORT);
    /* shared path between tws and tws2 is stored once */
    assert(L.wd[layout_find_widget(&L, "tws")].path == L.wd[layout_find_widget(&L, "tws2")].path);

    /* values, staleness, text */
    char s[32];
    int bsp = layout_find_widget(&L, "bsp");
    layout_widget_text(&L, &L.wd[bsp], 1000, s, sizeof s);
    assert(!strcmp(s, "--"));
    assert(layout_set_path(&L, "navigation.speedThroughWater", V_NUM, 3.0, NULL, 1000) >= 0);
    layout_widget_text(&L, &L.wd[bsp], 2000, s, sizeof s);
    assert(!strcmp(s, "5.8"));
    layout_widget_text(&L, &L.wd[bsp], 7000, s, sizeof s);
    assert(!strcmp(s, "--"));
    /* a non-finite value is not a number for bars, sliders and dials */
    layout_set_path(&L, "navigation.speedThroughWater", V_NUM, NAN, NULL, 8000);
    double nanv;
    assert(!layout_widget_num(&L, &L.wd[bsp], 8000, &nanv));
    layout_widget_text(&L, &L.wd[bsp], 8000, s, sizeof s);
    assert(!strcmp(s, "--"));
    assert(layout_set_path(&L, "not.subscribed", V_NUM, 1, NULL, 1) == -1);
    layout_set_path(&L, "electrical.switches.navLights.state", V_BOOL, 1, NULL, 1000);
    assert(layout_path_truthy(&L, L.wd[navl].state, 999999));

    /* commands */
    cJSON *v = cJSON_CreateString("HELLO");
    assert(layout_command(&L, "navl", "text", v) && !strcmp(L.wd[navl].text, "HELLO") && L.wd[navl].rev == 1);
    cJSON_Delete(v);
    v = cJSON_CreateFalse();
    assert(layout_command(&L, "dpt", "visible", v) && L.wd[layout_find_widget(&L, "dpt")].hidden);
    cJSON_Delete(v);
    v = cJSON_CreateNumber(0.5);
    assert(layout_command(&L, "back", "value", v));
    double si;
    assert(layout_widget_num(&L, &L.wd[back], 0, &si) && si == 0.5);
    assert(!layout_command(&L, "nope", "text", v));
    cJSON_Delete(v);
    v = cJSON_CreateString("#ffffff");
    layout_command(&L, "navl", "color", v);
    cJSON_Delete(v);
    assert(layout_color(&L, L.wd[navl].color, C_FG) == 0xFFFFFF);
    L.night_mode = true;
    assert(layout_color(&L, L.wd[navl].color, C_FG) == 0xBF0000);   /* white -> red at night */
    assert(layout_color(&L, L.wd[soc].bg, C_FG) == 0x120000);

    /* orientation: portrait layouts rotate the landscape panel by 90 unless the plugin says otherwise */
    assert(L.w == 720 && L.h == 1280 && L.screen_rot == 90);
    cJSON *land = cJSON_Parse("{\"v\":2,\"w\":1280,\"h\":720,\"pages\":[{\"id\":\"a\",\"widgets\":[]}]}");
    assert(layout_parse(&L, land, err, sizeof err) && L.screen_rot == 0);
    cJSON_ReplaceItemInObject(land, "w", cJSON_CreateNumber(1280));
    cJSON_AddNumberToObject(land, "rot", 180);
    assert(layout_parse(&L, land, err, sizeof err) && L.screen_rot == 180);
    cJSON_Delete(land);

    test_pilot();
    test_widgets();
    test_panel();

    /* bad input */
    cJSON *bad = cJSON_Parse("{\"v\":1,\"pages\":[]}");
    assert(!layout_parse(&L, bad, err, sizeof err));
    cJSON_Delete(bad);

    cJSON_Delete(j);
    free(json);
    printf("layout tests passed\n");
    return 0;
}
