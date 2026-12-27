/*
 * net.h for the players.
 *
 *  - The addresses come from the operating system (getifaddrs / GetAdaptersAddresses);
 *    the interface carrying the traffic is the one holding the default-route
 *    source address, and net_route_changes() counts its changes, as on the board.
 *  - Wi-Fi on the Settings screen:
 *      network = networkmanager (Linux, nmcli): scan, join, forget, as the
 *        firmware does with the ESP32-C6. The network chosen on the screen is the
 *        NetworkManager connection "DisplaySK".
 *      network = system: the OS manages the network; Settings shows its address
 *        (NET_WIFI_SYSTEM) and no Wi-Fi buttons.
 *      network = auto: networkmanager where nmcli answers, else system.
 * Every call is non-blocking: nmcli runs in this file's own thread.
 */
#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "plat.h"
#include "player.h"
#include "player_config.h"
#include "player_pure.h"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__linux__) && !defined(__ANDROID__)
#define HAS_NM 1                          /* NetworkManager is worth looking for */
#endif

#ifdef _WIN32
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

static const char *TAG = "net";

#define CON_NAME "DisplaySK"

static plat_mutex_t s_m;
static bool s_nm;                         /* NetworkManager mode */
static net_wifi_status_t s_st;            /* under s_m */
static char s_active[12] = "none";
static char s_src[16];                    /* default-route source address */
static unsigned s_routes;
#ifdef HAS_NM
static char s_wifi_if[32];                /* Wi-Fi device (nm) */
#endif

/* scan + commands (under s_m) */
static bool s_scan_req, s_scan_done;
static net_ap_t s_aps[24];
static int s_naps;
static bool s_set_req, s_forget_req;
static char s_set_ssid[NET_SSID_MAX], s_set_pass[NET_PASS_MAX];
static plat_cond_t s_wake;

/* disconnect reasons (net_wifi_status_t.reason) */
enum { R_NONE, R_PASSWORD, R_NOT_FOUND, R_FAILED, R_NO_NM };

/* ------------------------------------------------------------ interfaces -- */

typedef struct { char name[64]; char ip[16]; bool wifi; bool physical; } nif_t;

#if defined(__APPLE__) && !TARGET_OS_IPHONE
/* "Hardware Port: Wi-Fi / Device: en0" from networksetup, once */
static char s_mac_wifi[8][16];
static void mac_wifi_ports(void)
{
    static bool done;
    if (done) return;
    done = true;
    FILE *p = popen("/usr/sbin/networksetup -listallhardwareports 2>/dev/null", "r");
    if (!p) return;
    char line[256];
    bool wifi = false;
    int n = 0;
    while (fgets(line, sizeof line, p)) {
        if (!strncmp(line, "Hardware Port:", 14)) wifi = strstr(line, "Wi-Fi") || strstr(line, "AirPort");
        else if (wifi && !strncmp(line, "Device:", 7) && n < 8) {
            sscanf(line + 7, "%15s", s_mac_wifi[n++]);
            wifi = false;
        }
    }
    pclose(p);
}
#endif

#ifndef _WIN32
static bool is_wifi_if(const char *name)
{
#if defined(__ANDROID__)                  /* /sys/class/net is closed to apps */
    return !strncmp(name, "wlan", 4) || !strncmp(name, "swlan", 5);
#elif defined(__APPLE__) && TARGET_OS_IPHONE
    return !strcmp(name, "en0");
#elif defined(__linux__)
    char p[160];
    struct stat st;
    snprintf(p, sizeof p, "/sys/class/net/%s/wireless", name);
    if (stat(p, &st) == 0) return true;
    snprintf(p, sizeof p, "/sys/class/net/%s/phy80211", name);
    return stat(p, &st) == 0;
#elif defined(__APPLE__)
    mac_wifi_ports();
    for (int i = 0; i < 8; i++) if (s_mac_wifi[i][0] && !strcmp(s_mac_wifi[i], name)) return true;
    return false;
#else
    (void)name;
    return false;
#endif
}

static bool is_physical_if(const char *name)
{
#if defined(__ANDROID__)
    return !strncmp(name, "eth", 3) || !strncmp(name, "usb", 3);
#elif defined(__linux__)
    char p[160];
    struct stat st;
    snprintf(p, sizeof p, "/sys/class/net/%s/device", name);
    return stat(p, &st) == 0;
#elif defined(__APPLE__)
    return !strncmp(name, "en", 2);
#else
    (void)name;
    return true;
#endif
}
#endif

static int list_ifs(nif_t *out, int max)
{
    int n = 0;
#ifdef _WIN32
    ULONG len = 32 * 1024;
    IP_ADAPTER_ADDRESSES *aa = malloc(len);
    if (aa && GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, NULL, aa, &len) == NO_ERROR) {
        for (IP_ADAPTER_ADDRESSES *a = aa; a && n < max; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            for (IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u && n < max; u = u->Next) {
                struct sockaddr_in *sin = (struct sockaddr_in *)u->Address.lpSockaddr;
                if (sin->sin_family != AF_INET) continue;
                snprintf(out[n].name, sizeof out[n].name, "%s", a->AdapterName);
                inet_ntop(AF_INET, &sin->sin_addr, out[n].ip, sizeof out[n].ip);
                out[n].wifi = a->IfType == IF_TYPE_IEEE80211;
                out[n].physical = a->IfType == IF_TYPE_IEEE80211 || a->IfType == IF_TYPE_ETHERNET_CSMACD;
                n++;
            }
        }
    }
    free(aa);
#else
    struct ifaddrs *ifs = NULL;
    if (getifaddrs(&ifs) != 0) return 0;
    for (struct ifaddrs *i = ifs; i && n < max; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
        if ((i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP) || !(i->ifa_flags & IFF_RUNNING)) continue;
        snprintf(out[n].name, sizeof out[n].name, "%s", i->ifa_name);
        inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, out[n].ip, sizeof out[n].ip);
        out[n].wifi = is_wifi_if(i->ifa_name);
        out[n].physical = out[n].wifi || is_physical_if(i->ifa_name);
        n++;
    }
    freeifaddrs(ifs);
#endif
    return n;
}

/* Source address of the default route (no packet is sent). */
static bool default_src(char *ip, int n)
{
    plat_sock_t s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == PLAT_BAD_SOCK) return false;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(53);
    a.sin_addr.s_addr = inet_addr("192.0.2.1");   /* TEST-NET: only the route is looked up */
    bool ok = false;
    if (connect(s, (struct sockaddr *)&a, sizeof a) == 0) {
        struct sockaddr_in me;
        socklen_t l = sizeof me;
        if (getsockname(s, (struct sockaddr *)&me, &l) == 0 && me.sin_addr.s_addr) {
            inet_ntop(AF_INET, &me.sin_addr, ip, (socklen_t)n);
            ok = true;
        }
    }
    plat_sock_close(s);
    return ok;
}

/* ---------------------------------------------------------------- nmcli -- */

#ifdef HAS_NM
/* Run a program (no shell) and collect its stdout; returns its exit code, -1 if it could not run. */
static int run(char *const argv[], char *out, size_t on, int timeout_ms)
{
    int pfd[2];
    if (pipe(pfd) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(pfd[0]); close(pfd[1]); return -1; }
    if (pid == 0) {
        dup2(pfd[1], 1);
        int dn = open("/dev/null", 0);
        if (dn >= 0) dup2(dn, 2);
        close(pfd[0]);
        close(pfd[1]);
        setenv("LC_ALL", "C", 1);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(pfd[1]);
    size_t len = 0;
    int64_t end = plat_mono_us() + (int64_t)timeout_ms * 1000;
    for (;;) {
        int left = (int)((end - plat_mono_us()) / 1000);
        if (left <= 0) { kill(pid, 9); break; }
        if (plat_sock_wait(pfd[0], left) <= 0) continue;
        char tmp[1024];
        ssize_t r = read(pfd[0], tmp, sizeof tmp);
        if (r <= 0) break;
        if (out && len + 1 < on) {
            size_t c = (size_t)r < on - 1 - len ? (size_t)r : on - 1 - len;
            memcpy(out + len, tmp, c);
            len += c;
        }
    }
    if (out) out[len] = 0;
    close(pfd[0]);
    int st = 0;
    if (waitpid(pid, &st, 0) < 0) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static bool nm_available(void)
{
    char out[256];
    char *a[] = { "nmcli", "-t", "-f", "RUNNING", "general", NULL };
    return run(a, out, sizeof out, 5000) == 0 && strstr(out, "running");
}

static void nm_find_wifi(void)
{
    static char out[4096];
    char *a[] = { "nmcli", "-t", "-f", "DEVICE,TYPE", "device", NULL };
    s_wifi_if[0] = 0;
    if (run(a, out, sizeof out, 5000) != 0) return;
    for (char *line = strtok(out, "\n"); line; line = strtok(NULL, "\n")) {
        char *f[4];
        if (nm_split(line, f, 4) >= 2 && !strcmp(f[1], "wifi")) { snprintf(s_wifi_if, sizeof s_wifi_if, "%s", f[0]); return; }
    }
}

static void nm_status(net_wifi_status_t *st)
{
    static char out[4096];
    if (!s_wifi_if[0]) nm_find_wifi();
    if (!s_wifi_if[0]) { st->state = NET_WIFI_ABSENT; return; }
    char *a[] = { "nmcli", "-t", "-f", "GENERAL.STATE,GENERAL.CONNECTION", "device", "show", s_wifi_if, NULL };
    if (run(a, out, sizeof out, 5000) != 0) { st->state = NET_WIFI_NO_CHIP; return; }
    int code = 0;
    char con[128] = "";
    for (char *line = strtok(out, "\n"); line; line = strtok(NULL, "\n")) {
        if (!strncmp(line, "GENERAL.STATE:", 14)) code = atoi(line + 14);
        else if (!strncmp(line, "GENERAL.CONNECTION:", 19)) snprintf(con, sizeof con, "%s", line + 19);
    }
    /* the SSID of the active connection, and its signal */
    char *b[] = { "nmcli", "-t", "-f", "ACTIVE,SSID,SIGNAL", "device", "wifi", "list", "ifname", s_wifi_if, "--rescan", "no", NULL };
    st->ssid[0] = 0;
    st->rssi = 0;
    if (code >= 40 && run(b, out, sizeof out, 5000) == 0) {
        for (char *line = strtok(out, "\n"); line; line = strtok(NULL, "\n")) {
            char *f[4];
            if (nm_split(line, f, 4) >= 3 && !strcmp(f[0], "yes")) {
                snprintf(st->ssid, sizeof st->ssid, "%s", f[1]);
                st->rssi = atoi(f[2]) / 2 - 100;
            }
        }
    }
    if (!st->ssid[0] && con[0]) snprintf(st->ssid, sizeof st->ssid, "%s", con);
    plat_mutex_lock(&s_m);
    if (!st->ssid[0] && s_set_ssid[0]) snprintf(st->ssid, sizeof st->ssid, "%s", s_set_ssid);   /* the network last chosen */
    plat_mutex_unlock(&s_m);
    char *c[] = { "nmcli", "-t", "-f", "NAME", "connection", "show", NULL };
    st->from_nvs = false;
    if (run(c, out, sizeof out, 5000) == 0) {
        for (char *line = strtok(out, "\n"); line; line = strtok(NULL, "\n")) if (!strcmp(line, CON_NAME)) st->from_nvs = true;
    }
    /* NetworkManager device states: 20 unavailable, 30 disconnected, 40-90 connecting, 100 connected */
    if (code >= 100) st->state = NET_WIFI_CONNECTED;
    else if (code >= 40) st->state = NET_WIFI_CONNECTING;
    else if (code == 20) st->state = NET_WIFI_NO_CHIP;
    else if (st->reason) st->state = NET_WIFI_FAILED;
    else if (st->from_nvs || con[0]) st->state = NET_WIFI_CONNECTING;
    else st->state = NET_WIFI_NOT_SET;
}

static void nm_scan(void)
{
    static char out[16384];
    char *a[] = { "nmcli", "-t", "-f", "SSID,SIGNAL,SECURITY", "device", "wifi", "list", "--rescan", "yes", NULL };
    net_ap_t aps[24];
    int n = 0;
    if (run(a, out, sizeof out, 20000) == 0) {
        for (char *line = strtok(out, "\n"); line; line = strtok(NULL, "\n")) {
            char *f[4];
            if (nm_split(line, f, 4) < 3 || !f[0][0]) continue;   /* hidden networks left out */
            int rssi = atoi(f[1]) / 2 - 100;
            int k;
            for (k = 0; k < n && strcmp(aps[k].ssid, f[0]); k++) { }
            if (k < n) { if (rssi > aps[k].rssi) aps[k].rssi = (int8_t)rssi; continue; }
            if (n == 24) continue;
            snprintf(aps[n].ssid, sizeof aps[n].ssid, "%s", f[0]);
            aps[n].rssi = (int8_t)rssi;
            aps[n].secure = f[2][0] && strcmp(f[2], "--") != 0;
            n++;
        }
    }
    for (int i = 1; i < n; i++)   /* strongest first */
        for (int j = i; j > 0 && aps[j].rssi > aps[j - 1].rssi; j--) { net_ap_t t = aps[j]; aps[j] = aps[j - 1]; aps[j - 1] = t; }
    plat_mutex_lock(&s_m);
    memcpy(s_aps, aps, sizeof aps[0] * (size_t)n);
    s_naps = n;
    s_scan_done = true;
    plat_mutex_unlock(&s_m);
}

static uint8_t nm_join(const char *ssid, const char *pass)
{
    char out[1024];
    char *del[] = { "nmcli", "connection", "delete", CON_NAME, NULL };
    run(del, NULL, 0, 10000);
    char *add[24];
    int k = 0;
    add[k++] = "nmcli"; add[k++] = "connection"; add[k++] = "add"; add[k++] = "type"; add[k++] = "wifi";
    add[k++] = "con-name"; add[k++] = CON_NAME; add[k++] = "ifname"; add[k++] = s_wifi_if;
    add[k++] = "ssid"; add[k++] = (char *)ssid;
    add[k++] = "connection.autoconnect-priority"; add[k++] = "100";
    if (pass[0]) { add[k++] = "wifi-sec.key-mgmt"; add[k++] = "wpa-psk"; add[k++] = "wifi-sec.psk"; add[k++] = (char *)pass; }
    bool known = false;
    plat_mutex_lock(&s_m);
    for (int i = 0; i < s_naps; i++) if (!strcmp(s_aps[i].ssid, ssid)) known = true;
    plat_mutex_unlock(&s_m);
    if (!known) { add[k++] = "802-11-wireless.hidden"; add[k++] = "yes"; }
    add[k] = NULL;
    if (run(add, out, sizeof out, 15000) != 0) { ESP_LOGW(TAG, "nmcli could not add the network"); return R_FAILED; }
    char *up[] = { "nmcli", "-w", "45", "connection", "up", CON_NAME, NULL };
    int r = run(up, out, sizeof out, 50000);
    if (r == 0) { ESP_LOGI(TAG, "Wi-Fi: joined %s", ssid); return R_NONE; }
    ESP_LOGW(TAG, "Wi-Fi: joining %s failed (nmcli %d)", ssid, r);
    /* nmcli: 4 = activation failed (usually the secrets), 10 = not found */
    return r == 4 ? (pass[0] ? R_PASSWORD : R_FAILED) : r == 10 ? R_NOT_FOUND : R_FAILED;
}
#endif

const char *net_wifi_reason_text(uint8_t r)
{
    switch (r) {
    case R_NONE: return "";
    case R_PASSWORD: return "wrong password?";
    case R_NOT_FOUND: return "network not found";
    case R_NO_NM: return "NetworkManager not running";
    default: return "could not connect";
    }
}

/* ------------------------------------------------------------- monitor -- */

static void refresh_links(void)
{
    nif_t ifs[16];
    int n = list_ifs(ifs, 16);
    char src[16] = "";
    default_src(src, sizeof src);
    const char *act = "none";
    char eth[16] = "", wifi_ip[16] = "", sys_name[64] = "";
    for (int i = 0; i < n; i++) {
        if (ifs[i].wifi && !wifi_ip[0]) snprintf(wifi_ip, sizeof wifi_ip, "%s", ifs[i].ip);
        if (!ifs[i].wifi && ifs[i].physical && !eth[0]) snprintf(eth, sizeof eth, "%s", ifs[i].ip);
        if (src[0] && !strcmp(ifs[i].ip, src)) {
            act = ifs[i].wifi ? "wifi" : "ethernet";
            snprintf(sys_name, sizeof sys_name, "%s", ifs[i].wifi ? "Wi-Fi" : "");
        }
    }
    if (src[0] && !strcmp(act, "none")) act = "ethernet";   /* a VPN or a virtual link: still a route */
    plat_mutex_lock(&s_m);
    if (strcmp(act, s_active) != 0 || strcmp(src, s_src) != 0) {
        /* the interface (or address) carrying the traffic went away or changed:
           a socket opened on the old one is dead or stuck */
        if (s_src[0]) s_routes++;
        ESP_LOGI(TAG, "network route: %s %s -> %s %s", s_active, s_src[0] ? s_src : "-", act, src[0] ? src : "-");
        snprintf(s_active, sizeof s_active, "%s", act);
        snprintf(s_src, sizeof s_src, "%s", src);
    }
    snprintf(s_st.eth_ip, sizeof s_st.eth_ip, "%s", eth);
    if (!s_nm) {
        s_st.state = NET_WIFI_SYSTEM;
        snprintf(s_st.ip, sizeof s_st.ip, "%s", src);
        snprintf(s_st.ssid, sizeof s_st.ssid, "%s", sys_name);
        s_st.from_nvs = false;
    } else {
        snprintf(s_st.ip, sizeof s_st.ip, "%s", wifi_ip);
    }
    plat_mutex_unlock(&s_m);
}

#ifdef HAS_NM
static void nm_look(bool first)
{
    bool ok = nm_available(), was = s_nm;
    if (ok) nm_find_wifi();
    if (!ok && first && g_cfg.net == PN_NM) ESP_LOGW(TAG, "NetworkManager (nmcli) not available yet: Wi-Fi from the operating system");
    plat_mutex_lock(&s_m);
    s_nm = was || (ok && (g_cfg.net == PN_NM || s_wifi_if[0]));
    plat_mutex_unlock(&s_m);
    if (s_nm && (!was || s_wifi_if[0]))
        ESP_LOGI(TAG, "Wi-Fi on the Settings screen via NetworkManager (%s)", s_wifi_if[0] ? s_wifi_if : "no Wi-Fi device");
}
#endif

static void net_thread(void *arg)
{
    (void)arg;
#ifdef HAS_NM
    int64_t began = plat_mono_us(), next_look = 0;
    bool look = g_cfg.net == PN_NM || g_cfg.net == PN_AUTO;
    int64_t next_status = 0;
#endif
    for (;;) {
        refresh_links();
#ifdef HAS_NM
        if (look && plat_mono_us() >= next_look) {
            /* at power-up the player is often there before NetworkManager, or before the Wi-Fi chip */
            bool first = next_look == 0, early = plat_mono_us() - began < 60 * 1000000LL;
            nm_look(first);
            look = !s_wifi_if[0] && (early || g_cfg.net == PN_NM);
            next_look = plat_mono_us() + (early ? 3 : 30) * 1000000LL;
        }
        if (s_nm) {
            plat_mutex_lock(&s_m);
            bool scan = s_scan_req, set = s_set_req, forget = s_forget_req;
            char ssid[NET_SSID_MAX], pass[NET_PASS_MAX];
            memcpy(ssid, s_set_ssid, sizeof ssid);
            memcpy(pass, s_set_pass, sizeof pass);
            s_scan_req = s_set_req = s_forget_req = false;
            memset(s_set_pass, 0, sizeof s_set_pass);
            plat_mutex_unlock(&s_m);
            if (scan) nm_scan();
            if (forget) {
                char *del[] = { "nmcli", "connection", "delete", CON_NAME, NULL };
                run(del, NULL, 0, 10000);
                plat_mutex_lock(&s_m);
                s_st.reason = R_NONE;
                plat_mutex_unlock(&s_m);
                next_status = 0;
            }
            if (set) {
                uint8_t r = nm_join(ssid, pass);
                memset(pass, 0, sizeof pass);
                plat_mutex_lock(&s_m);
                s_st.reason = r;
                plat_mutex_unlock(&s_m);
                next_status = 0;
            }
            if (plat_mono_us() >= next_status) {
                net_wifi_status_t st;
                plat_mutex_lock(&s_m);
                st = s_st;
                plat_mutex_unlock(&s_m);
                nm_status(&st);
                plat_mutex_lock(&s_m);
                if (s_set_req) st.state = NET_WIFI_CONNECTING;   /* a newer choice is waiting */
                st.reason = s_st.reason;
                if (st.state == NET_WIFI_CONNECTED) st.reason = s_st.reason = R_NONE;
                snprintf(st.eth_ip, sizeof st.eth_ip, "%s", s_st.eth_ip);
                snprintf(st.ip, sizeof st.ip, "%s", s_st.ip);
                s_st = st;
                plat_mutex_unlock(&s_m);
                next_status = plat_mono_us() + 2000000;
            }
        }
#endif
        plat_mutex_lock(&s_m);
        if (!s_scan_req && !s_set_req && !s_forget_req) plat_cond_wait_ms(&s_wake, &s_m, 1000);
        plat_mutex_unlock(&s_m);
    }
}

esp_err_t net_start(void)
{
    plat_mutex_init(&s_m);
    plat_cond_init(&s_wake);
    s_st.state = NET_WIFI_SYSTEM;
    refresh_links();
    plat_thread_t t;
    return plat_thread_start(&t, net_thread, NULL) ? ESP_OK : ESP_FAIL;
}

const char *net_active(void)
{
    static char a[12];
    plat_mutex_lock(&s_m);
    snprintf(a, sizeof a, "%s", s_active);
    plat_mutex_unlock(&s_m);
    return a;
}

int net_wifi_rssi(void)
{
    plat_mutex_lock(&s_m);
    int r = s_st.state == NET_WIFI_CONNECTED ? s_st.rssi : 0;
    plat_mutex_unlock(&s_m);
    return r;
}

bool net_up(void)
{
    plat_mutex_lock(&s_m);
    bool up = strcmp(s_active, "none") != 0;
    plat_mutex_unlock(&s_m);
    return up;
}

unsigned net_route_changes(void)
{
    plat_mutex_lock(&s_m);
    unsigned r = s_routes;
    plat_mutex_unlock(&s_m);
    return r;
}

/* The route may well be the same after the app was suspended, but its sockets are dead. */
void net_player_resumed(void)
{
    plat_mutex_lock(&s_m);
    s_routes++;
    plat_mutex_unlock(&s_m);
}

void net_wifi_status(net_wifi_status_t *st)
{
    plat_mutex_lock(&s_m);
    *st = s_st;
    if (s_set_req) st->state = NET_WIFI_CONNECTING;
    plat_mutex_unlock(&s_m);
}

/* The operating system sets the computer's addresses: no Address button on the Settings screen. */
bool net_ip_get(net_if_t i, net_ip_t *cfg, net_ip_t *now) { (void)i; (void)cfg; (void)now; return false; }
nip_err_t net_ip_set(net_if_t i, const net_ip_t *a) { (void)i; (void)a; return NIP_UNAVAILABLE; }

esp_err_t net_wifi_scan_start(void)
{
    plat_mutex_lock(&s_m);
    if (!s_nm) { plat_mutex_unlock(&s_m); return ESP_ERR_NOT_SUPPORTED; }
    s_scan_req = true;
    s_scan_done = false;
    plat_cond_broadcast(&s_wake);
    plat_mutex_unlock(&s_m);
    return ESP_OK;
}

int net_wifi_scan_results(net_ap_t *out, int max)
{
    plat_mutex_lock(&s_m);
    int n = -1;
    if (s_scan_done) {
        n = s_naps < max ? s_naps : max;
        memcpy(out, s_aps, sizeof out[0] * (size_t)n);
    }
    plat_mutex_unlock(&s_m);
    return n;
}

esp_err_t net_wifi_set(const char *ssid, const char *password)
{
    plat_mutex_lock(&s_m);
    if (!s_nm) { plat_mutex_unlock(&s_m); return ESP_ERR_NOT_SUPPORTED; }
    snprintf(s_set_ssid, sizeof s_set_ssid, "%s", ssid);
    snprintf(s_set_pass, sizeof s_set_pass, "%s", password ? password : "");
    snprintf(s_st.ssid, sizeof s_st.ssid, "%s", ssid);
    s_st.reason = 0;
    s_set_req = true;
    plat_cond_broadcast(&s_wake);
    plat_mutex_unlock(&s_m);
    return ESP_OK;
}

esp_err_t net_wifi_forget(void)
{
    plat_mutex_lock(&s_m);
    if (!s_nm) { plat_mutex_unlock(&s_m); return ESP_ERR_NOT_SUPPORTED; }
    s_forget_req = true;
    s_st.from_nvs = false;
    s_set_ssid[0] = 0;
    plat_cond_broadcast(&s_wake);
    plat_mutex_unlock(&s_m);
    return ESP_OK;
}
