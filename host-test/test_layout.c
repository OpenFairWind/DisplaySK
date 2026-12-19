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
    assert(fabs(unit_to_display(U_ANGLE, D2R(-30)) + 30) < 1e-9);
    /* hostile values from a delta: must return (no hang) and show "--" */
    assert(strstr(fmt(U_ANGLE, 0, 1e20), "\xC2\xB0"));   /* nonsense, but it returns */
    assert(!strcmp(fmt(U_ANGLE, 0, -INFINITY), "--"));
    assert(!strcmp(fmt(U_BEARING, 0, NAN), "--"));
    assert(!strcmp(fmt(U_KN, 1, INFINITY), "--"));
    assert(!strcmp(fmt(U_ANGLE, 0, D2R(-42 - 3600)), "42\xC2\xB0P"));   /* large but sane: still wraps */
    assert(!strcmp(fmt(U_ANGLE, 0, D2R(540)), "180\xC2\xB0"));
    assert(fabs(unit_to_display(U_ANGLE, D2R(181)) + 179) < 1e-9);
    for (int u = U_RAW; u <= U_PCT; u++) {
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

    /* bad input */
    cJSON *bad = cJSON_Parse("{\"v\":1,\"pages\":[]}");
    assert(!layout_parse(&L, bad, err, sizeof err));
    cJSON_Delete(bad);

    cJSON_Delete(j);
    free(json);
    printf("layout tests passed\n");
    return 0;
}
