/* Watt-32 start-up for the DOS internet netplay client. The packet driver and
   addresses come from WATTCP.CFG, optionally overridden in the Internet window. */
#include "../win/net_platform.h"
#include <dpmi.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

extern int _watt_do_exit;
/* Defined in Watt-32's sock_ini.c without a public prototype. */
extern WattUserConfigFunc W32_CALL _watt_user_config(WattUserConfigFunc fn);
extern void GUIhandler8h(void), handler8h(void);
extern void GUIinit36_4hz(void), GUIinit18_2hz(void), init60hz(void);

static int started, failed;

/* ztcp.c's UDP retransmission counters run at 60 Hz of wall-clock time.
   The Windows and SDL ports count them down in CheckTimers. DOS advances
   them here from the BIOS clock whenever the netplay layer is used. */
extern int CounterA, CounterB, PacketCounter, packettimeleft[256];
void DOSNetTimers(void)
{
    static NetMillis last;
    static unsigned long fraction;
    NetMillis now = NetTicks();
    unsigned long ticks, elapsed;
    if (!last) { last = now; return; }
    elapsed = now - last;
    last = now;
    if (elapsed > 10000) elapsed = 10000;
    fraction += elapsed * 60;
    ticks = fraction / 1000;
    fraction %= 1000;
    while (ticks--) {
        int i;
        if (CounterA > 0) CounterA--;
        if (CounterB > 0) CounterB--;
        if (PacketCounter)
            for (i = 0; i < 256; i++)
                if (packettimeleft[i] > 0) packettimeleft[i]--;
    }
}

/* ztcp.c pumps the window system while it waits. DOS input and sound are
   interrupt driven, so only the netplay timers need service. */
void UpdateVFrame(void) { DOSNetTimers(); }

static int W32_CALL quiet(char c)
{
    (void)c;
    return 0;
}

/* Network settings at the bottom of the Internet window, saved in zsnes.cfg.
   DOSNetMode is 0 (WATTCP.CFG only), 1 (DHCP), 2 (static) or 255 (AUTO,
   the default). AUTO uses WATTCP.CFG when Watt-32 finds one and DHCP
   otherwise. DOSNetEffective is the mode in use and the one shown in the GUI.
   Modes 1 and 2 still read WATTCP.CFG for packet-driver options, then
   override the addresses. */
unsigned char DOSNetMode = 255, DOSNetEffective = 1;
char DOSNetIP[16], DOSNetMask[16], DOSNetGateway[16], DOSNetDNS[16];

static int valid_address(const char *s)
{
    unsigned part[4];
    char tail;
    return sscanf(s, "%u.%u.%u.%u%c", &part[0], &part[1], &part[2], &part[3], &tail) == 4 &&
           part[0] < 256 && part[1] < 256 && part[2] < 256 && part[3] < 256;
}

static int wattcp_file(char *file, int size)
{
    return tcp_config_name(file, size) && !access(file, R_OK);
}

/* WATTCP.CFG mode shows the file's own addresses in the Internet window, so
   they can be edited and saved back. my_ip = dhcp leaves the IP box empty. */
void DOSNetLoadWattcp(void)
{
    static const char *const keys[] = {"my_ip", "netmask", "gateway", "nameserver"};
    char *const fields[] = {DOSNetIP, DOSNetMask, DOSNetGateway, DOSNetDNS};
    char file[260], line[256];
    unsigned i;
    FILE *f;
    for (i = 0; i < 4; i++) fields[i][0] = 0;
    if (!wattcp_file(file, sizeof(file)) || !(f = fopen(file, "r"))) return;
    while (fgets(line, sizeof(line), f)) {
        char *key = line + strspn(line, " \t"), *value;
        for (i = 0; i < 4; i++) {
            size_t n = strlen(keys[i]);
            if (strncasecmp(key, keys[i], n) || !strchr(" \t=", key[n])) continue;
            value = strchr(key, '=');
            if (!value) break;
            value += 1 + strspn(value + 1, " \t");
            value[strcspn(value, " \t\r\n;#")] = 0;
            if (valid_address(value)) strcpy(fields[i], value);
            else fields[i][0] = 0;
        }
    }
    fclose(f);
}

void DOSNetResolve(void)
{
    char file[260];
    DOSNetEffective = DOSNetMode <= 2 ? DOSNetMode : wattcp_file(file, sizeof(file)) ? 0 : 1;
}

/* One "KEY = VALUE" line of zsnes.cfg, both upper-cased by cfgload.asm. */
void DOSNetConfigLine(const char *key, int key_length, const char *value, int value_length)
{
    static const struct { const char *name; char *text; } fields[] = {
        {"NETIP", DOSNetIP}, {"NETMASK", DOSNetMask}, {"NETGATEWAY", DOSNetGateway}, {"NETDNS", DOSNetDNS}
    };
    unsigned i;
    if (value_length > 15) value_length = 15;
    if (key_length == 7 && !memcmp(key, "NETMODE", 7)) {
        DOSNetMode = value_length >= 4 && !memcmp(value, "DHCP", 4) ? 1 :
                     value_length >= 6 && !memcmp(value, "STATIC", 6) ? 2 :
                     value_length >= 6 && !memcmp(value, "WATTCP", 6) ? 0 : 255;
        return;
    }
    for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
        if (key_length == (int)strlen(fields[i].name) && !memcmp(key, fields[i].name, key_length)) {
            memcpy(fields[i].text, value, value_length);
            fields[i].text[value_length] = 0;
        }
}
static long W32_CALL inject_settings(int pass, const struct config_table *cfg)
{
    char file[260];
    (void)pass;
    if (wattcp_file(file, sizeof(file)))
        tcp_inject_config(cfg, "INCLUDE", file);
    if (DOSNetEffective == 1) {
        tcp_inject_config(cfg, "MY_IP", "dhcp");
    } else {
        if (valid_address(DOSNetIP)) tcp_inject_config(cfg, "MY_IP", DOSNetIP);
        if (valid_address(DOSNetMask)) tcp_inject_config(cfg, "NETMASK", DOSNetMask);
        if (valid_address(DOSNetGateway)) tcp_inject_config(cfg, "GATEWAY", DOSNetGateway);
    }
    if (valid_address(DOSNetDNS)) tcp_inject_config(cfg, "NAMESERVER", DOSNetDNS);
    return 1;
}

int NetStartup(void)
{
    extern unsigned long StateBackup;
    int (W32_CALL *saved)(char) = _outch;
    __dpmi_paddr vector;
    if (started) return failed;
    started = 1;
    /* Rollback keeps 16 frames of 512 KiB each. Other ports allocate this
       at start-up; DOS allocates it only when internet netplay begins. */
    if (!StateBackup) {
        void *backup = malloc(4096*128*16+4096+0x1000);
        if (!backup) return failed = -1;
        StateBackup = ((unsigned long)backup & ~0x1ful) + 0x40;
    }
    /* Text output would corrupt the graphics screen, and a failed
       configuration must return to the GUI instead of exiting. */
    _outch = quiet;
    _watt_do_exit = 0;
    DOSNetResolve();
    _watt_no_config = DOSNetEffective != 0;
    _watt_user_config(DOSNetEffective ? inject_settings : NULL);
    /* A restart from APPLY skips Watt-32's timer set-up, and DHCP waits
       on its timeouts, so use the start-up clock again until it is done. */
    hires_timer(1);
    failed = sock_init() ? -1 : 0;
    _outch = saved;
    /* The 8254 clock reader reprograms PIT channel 0 for an 18.2 Hz
       period. Use Watt-32's PIT-free clock and restore ZSNES's rate. */
    hires_timer(0);
    __dpmi_get_protected_mode_interrupt_vector(8, &vector);
    if (vector.offset32 == (unsigned long)GUIhandler8h) GUIinit36_4hz();
    else if (vector.offset32 == (unsigned long)handler8h) init60hz();
    else GUIinit18_2hz();
    return failed;
}

/* Text under the Internet window's buttons, shared with ztcp.c. */
extern char hostname[50];

static void describe(void)
{
    char ip[20];
    if (failed) strcpy(hostname, DOSNetEffective == 1 ? "DHCP FAILED" : "NO NETWORK, CHECK SETTINGS");
    else sprintf(hostname, "YOUR IP: %s", _inet_ntoa(ip, my_ip_addr));
}

/* GetHostName on DOS: start Watt-32 and show the local address. */
void DOSNetDescribe(void)
{
    NetStartup();
    if (DOSNetEffective == 0) DOSNetLoadWattcp();
    describe();
}

/* APPLY in the Internet window restarts Watt-32 with the new addresses.
   The GUI then saves zsnes.cfg. Returns 0 when the stack came up. */
int DOSNetApply(void)
{
    if (started && !failed) sock_exit();
    started = failed = 0;
    NetStartup();
    describe();
    return failed;
}

/* SAVE WATTCP.CFG in the Internet window. Writes the boxes' DHCP or static addresses
   to the file Watt-32 reads, keeping every other line, such as packet-driver
   options. Lines for the replaced keys are dropped. The result is shown on
   the status line. Returns 0 on success. */
int DOSNetSaveWattcp(void)
{
    static const char *const keys[] = {"my_ip", "netmask", "gateway", "nameserver"};
    char file[260], temp[264], line[256];
    FILE *in, *out;
    unsigned i;
    int mode = DOSNetEffective;
    /* In WATTCP.CFG mode the boxes hold the file's values. No IP means DHCP. */
    if (mode == 0) mode = valid_address(DOSNetIP) ? 2 : 1;
    else if (mode == 2 && !valid_address(DOSNetIP)) {
        strcpy(hostname, "ENTER A VALID IP");
        return -1;
    }
    if (!tcp_config_name(file, sizeof(file))) {
        strcpy(hostname, "NO PATH FOR WATTCP.CFG");
        return -1;
    }
    strcpy(temp, file);
    strcpy(strrchr(temp, '.'), ".$$$");
    out = fopen(temp, "w");
    if (!out) {
        strcpy(hostname, "CANNOT WRITE WATTCP.CFG");
        return -1;
    }
    in = fopen(file, "r");
    while (in && fgets(line, sizeof(line), in)) {
        const char *key = line + strspn(line, " \t");
        int replaced = 0;
        for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
            size_t n = strlen(keys[i]);
            if (!strncasecmp(key, keys[i], n) && strchr(" \t=", key[n])) replaced = 1;
        }
        if (!replaced) fputs(line, out);
    }
    if (in) fclose(in);
    if (mode == 1) {
        fputs("my_ip = dhcp\n", out);
    } else {
        fprintf(out, "my_ip = %s\n", DOSNetIP);
        if (valid_address(DOSNetMask)) fprintf(out, "netmask = %s\n", DOSNetMask);
        if (valid_address(DOSNetGateway)) fprintf(out, "gateway = %s\n", DOSNetGateway);
    }
    if (valid_address(DOSNetDNS)) fprintf(out, "nameserver = %s\n", DOSNetDNS);
    if (fclose(out) || (remove(file) && !access(file, F_OK)) || rename(temp, file)) {
        remove(temp);
        strcpy(hostname, "CANNOT WRITE WATTCP.CFG");
        return -1;
    }
    strcpy(hostname, "SAVED WATTCP.CFG");
    return 0;
}
