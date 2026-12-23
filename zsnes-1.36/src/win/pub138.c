/* The emulator thread owns the public lobby and directory controls. */
#include "netplat.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>

extern unsigned char ClassicLobby, ChatNick[], RemoteDisconnect;
extern char CmdLineTCPIPAddress[], NetFilename[];
extern unsigned char NetServer, CmdLineNetPlay, UDPConfig;
extern unsigned int TCPIPPortNum;
unsigned int PublicLinkPort;
char ViewPending[202];
/* Both public lobby layouts occupy the emulator's existing netplay window. */
unsigned char PublicInLobby, PublicDirectory, PublicWaiting, PublicSwitchPending;
unsigned char PublicNickRequired, PublicGameInfo;
static char next_uri[360], password[65];
static int password_focus, picking;
extern char TCPIPAddress[];
int PublicLaunch(const char *);

static char link_join[32], entry[201], incoming[257];
enum { WIDTH = 37, CHAT_ROWS = 5, GAME_ROWS = 6, DETAIL_ROWS = 6, INFO_ROWS = 20, HISTORY = 256, MAX_GAMES = 4096 };
enum { NICK_REQUIRED = 1, NICK_SUBMITTED, NICK_REJECTED };
struct GameRow {
    unsigned long id;
    char name[128], display[WIDTH + 1], summary[WIDTH + 1];
};
static struct GameRow tables[2][MAX_GAMES];
/* Shared with the native scrollbar renderer and mouse handlers. */
int PublicChatTop, PublicChatCount, PublicGameTop, PublicGameCount, PublicDetailTop, PublicDetailCount;
static int table, pending_count, collecting, admitted;
static char endpoint[288], endpoint_port[8];
static char details[2][48][WIDTH + 1];
static int detail_table, detail_pending, reading_details, reading_gameinfo, gameinfo_capable;
static unsigned long detail_id;

static int cursor = -1, list_focus, chat_first;
static unsigned incoming_len;
static char history[HISTORY][WIDTH + 1];
static NetMillis probe_start, peer_rtt, refresh, last_click;
static int awaiting_peer;
extern unsigned char PublicFrame60;
static unsigned long clicked_id;
static NetMillis double_click_time(void)
{
#ifdef NET_POSIX
    return 500;
#else
    return GetDoubleClickTime();
#endif
}
extern void PublicLegacyChat(const char *s);
extern void PublicDrawText(int x, int y, int colour, const char *s);

extern void CartReset(void), CartCaps(void), CartPoll(void), DirectPoll(void), DirectReset(void);
void PublicDisconnectView(void) {
    CartReset();
    DirectReset();
    PublicDirectory = PublicWaiting = picking = password_focus = 0;
    password[0] = 0;
    PublicNickRequired = 0;
    PublicGameInfo = reading_gameinfo = gameinfo_capable = 0;
    PublicInLobby = admitted = collecting = PublicGameCount = PublicGameTop = list_focus = 0;
    chat_first = PublicChatTop = PublicChatCount = incoming_len = 0;
    cursor = -1;
    reading_details = PublicDetailTop = PublicDetailCount = 0;
    last_click = 0;
    entry[0] = ViewPending[0] = link_join[0] = 0;
}

void PeerTimerStart(void) {
    probe_start = NetTicks();
    awaiting_peer = 1;
}
void PeerTimerReceived(void) {
    if (awaiting_peer) {
        peer_rtt = NetTicks() - probe_start;
        awaiting_peer = 0;
    }
}
int PeerDefaultDelay(void) {
    unsigned hz = PublicFrame60 ? 60 : 30;
    if (peer_rtt >= 1000)
        return 19;
    {
        unsigned frames = (peer_rtt * hz + 999) / 1000;
        return frames == 0 ? 1 : frames > 19 ? 19 : frames;
    }
}

/* Dynamically resolve IPv6 APIs so the IPv4 path remains available on old Winsock. */
SOCKET PublicConnectSocket(const char *host, unsigned port, int udp) {
#ifdef NET_POSIX
    struct addrinfo hints, *addresses, *a;
#undef resolve /* Watt-32 maps its own resolve() to a namespaced symbol */
#define resolve getaddrinfo
#define release freeaddrinfo
#else
    HMODULE ws = GetModuleHandleA("ws2_32.dll");
    typedef int(WSAAPI * Resolve)(PCSTR, PCSTR, const ADDRINFOA *, PADDRINFOA *);
    typedef void(WSAAPI * Release)(PADDRINFOA);
    Resolve resolve = ws ? (Resolve)GetProcAddress(ws, "getaddrinfo") : NULL;
    Release release = ws ? (Release)GetProcAddress(ws, "freeaddrinfo") : NULL;
    ADDRINFOA hints, *addresses, *a;
#endif
    SOCKET sock = INVALID_SOCKET;
    char service[8], unbracketed[256];
    size_t len = strlen(host);
    sprintf(endpoint_port, ":%u", port);
    if (strchr(host, ':') && host[0] != '[')
        sprintf(endpoint, "[%.253s]", host);
    else
        sprintf(endpoint, "%.287s", host);
#ifndef NET_POSIX
    if (!resolve || !release) {
        /* Winsock 1.1 (Windows NT 3.1, Win32s, Windows 95 without Winsock 2): IPv4 only. */
        struct sockaddr_in v4;
        memset(&v4, 0, sizeof(v4));
        v4.sin_family = AF_INET;
        v4.sin_port = htons((unsigned short)port);
        v4.sin_addr.s_addr = inet_addr(host);
        if (v4.sin_addr.s_addr == INADDR_NONE) {
            struct hostent *h = gethostbyname(host);
            if (!h || h->h_addrtype != AF_INET) return INVALID_SOCKET;
            memcpy(&v4.sin_addr, h->h_addr_list[0], 4);
        }
        sock = socket(AF_INET, udp ? SOCK_DGRAM : SOCK_STREAM, 0);
        if (sock == INVALID_SOCKET) return INVALID_SOCKET;
        if (connect(sock, (struct sockaddr *)&v4, sizeof(v4))) { closesocket(sock); return INVALID_SOCKET; }
        return sock;
    }
#endif
    if (len > 2 && len < sizeof(unbracketed) && host[0] == '[' && host[len - 1] == ']') {
        memcpy(unbracketed, host + 1, len - 2);
        unbracketed[len - 2] = 0;
        host = unbracketed;
    }
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = udp ? SOCK_DGRAM : SOCK_STREAM;
    sprintf(service, "%u", port);
    if (resolve(host, service, &hints, &addresses))
        return INVALID_SOCKET;
    for (a = addresses; a; a = a->ai_next) {
        sock = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (sock == INVALID_SOCKET)
            continue;
#if defined(__DJGPP__) && defined(ZSNES_139N)
        if (udp && NetBindDatagrams(sock, a->ai_family)) {
            NetClose(&sock);
            continue;
        }
#endif
        if (!connect(sock, a->ai_addr, (NetAddrLen)a->ai_addrlen))
            break;
        closesocket(sock);
        sock = INVALID_SOCKET;
    }
    release(addresses);
#ifdef NET_POSIX
#undef resolve
#undef release
#endif
    return sock;
}

void PublicFormatPort(char *out) {sprintf(out,"%u",TCPIPPortNum);}
void PublicLobbyTitle(char *title, int chars) {
    const char *prefix = "CONNECTED TO ";
    int available = chars - (int)strlen(prefix) - (int)strlen(endpoint_port);
    if (PublicDirectory) { strcpy(title, PublicWaiting ? "WAITING GAMES" : "SERVERS"); return; }
    if (PublicGameInfo && !ClassicLobby) { strcpy(title, "GAME INFO"); return; }
    if (PublicNickRequired && !ClassicLobby) { strcpy(title, "CHANGE NICKNAME"); return; }
    if ((int)strlen(endpoint) > available) {
        const char *suffix = endpoint[0] == '[' ? "...]" : "...";
        sprintf(title, "%s%.*s%s%s", prefix, available - (int)strlen(suffix), endpoint, suffix, endpoint_port);
    }
    else
        sprintf(title, "%s%s%s", prefix, endpoint, endpoint_port);
}

static int refresh_pending(void) {
    return !strncmp(ViewPending, "/ROOMS", 6) && (!ViewPending[6] || ViewPending[6] == ' ');
}

static void queue_command(const char *s) {
    if ((!ViewPending[0] || refresh_pending()) && strlen(s) < sizeof(ViewPending))
        strcpy(ViewPending, s);
}

static int clamp(int i, int limit) { return i < 0 || limit < 0 ? 0 : i > limit ? limit : i; }

static void copy_text(char *dest, const char *text, size_t capacity)
{
    size_t length = strlen(text);
    if (length >= capacity) length = capacity - 1;
    memcpy(dest, text, length);
    dest[length] = 0;
}
void PublicAppendChat(const char *s) {
    int follow = PublicChatTop + CHAT_ROWS >= PublicChatCount;
    size_t len;
    do {
        int row;
        if (PublicChatCount == HISTORY) {
            chat_first = (chat_first + 1) % HISTORY;
            if (PublicChatTop)
                --PublicChatTop;
            --PublicChatCount;
        }
        row = (chat_first + PublicChatCount++) % HISTORY;
        len = strlen(s);
        if (len > WIDTH)
            len = WIDTH;
        memcpy(history[row], s, len);
        history[row][len] = 0;
        s += len;
    } while (*s);
    if (follow)
        PublicChatTop = clamp(PublicChatCount - CHAT_ROWS, PublicChatCount);
}

void PublicChatByte(unsigned ch) {
    if (!ch) {
        incoming[incoming_len] = 0;
        if (PublicInLobby)
            PublicAppendChat(incoming);
        incoming_len = 0;
    } else if (incoming_len + 1 < sizeof(incoming) && ch >= 32 && ch < 127) {
        incoming[incoming_len++] = (char)ch;
    }
}
static void select_row(int i) {
    int old = cursor;
    cursor = PublicGameCount ? clamp(i, PublicGameCount - 1) : -1;
    if (old != cursor) {
        PublicDetailTop = PublicDetailCount = 0;
        reading_details = 0;
        refresh = NetTicks() - 2000;
    }
    if (cursor < PublicGameTop)
        PublicGameTop = clamp(cursor, PublicGameCount);
    if (cursor >= PublicGameTop + (PublicDirectory ? 14 : GAME_ROWS))
        PublicGameTop = cursor - (PublicDirectory ? 14 : GAME_ROWS) + 1;
}
void PublicJoinSelected(void) {
    if (cursor >= 0 && cursor < PublicGameCount) {
        char cmd[96];
        if (PublicDirectory) {
            if (!strncmp(ViewPending,"DETAIL ",7)) ViewPending[0]=0;
            picking = 1;
            sprintf(cmd, "/PICK %lu", tables[table][cursor].id);
        } else
            sprintf(cmd, "/J %lu%s%s", tables[table][cursor].id, *password ? " " : "", password);
        queue_command(cmd);
    }
}
void PublicSubmitNick(void) {
    if (!PublicNickRequired || PublicNickRequired == NICK_SUBMITTED || ClassicLobby ||
        !entry[0] || ViewPending[0])
        return;
    sprintf(ViewPending, "/NICK %s", entry);
    PublicNickRequired = NICK_SUBMITTED;
}

void PublicRoomCommand(char *command) {
    if (gameinfo_capable && !PublicInLobby && !ClassicLobby && !strcmp(command, "/GAMEINFO"))
        strcat(command, " WINDOW");
}

void PublicGameInfoButton(int button) {
    if (!PublicGameInfo || ClassicLobby)
        return;
    if (button == 0)
        PublicGameInfo = 0;
    else
        PublicDetailTop = clamp(PublicDetailTop + button * INFO_ROWS, PublicDetailCount - INFO_ROWS);
}

void PublicLobbyInput(int key, int ascii) {
    size_t len = strlen(entry);
    if (PublicGameInfo) {
        if (key == 72 || key == 80)
            PublicDetailTop = clamp(PublicDetailTop + (key == 72 ? -1 : 1), PublicDetailCount - INFO_ROWS);
        else if (key == 73 || key == 81)
            PublicGameInfoButton(key == 73 ? -1 : 1);
        else if (ascii == 13 || ascii == 27)
            PublicGameInfoButton(0);
        return;
    }
    if (PublicNickRequired && !PublicDirectory) {
        if (PublicNickRequired == NICK_SUBMITTED)
            return;
        if (key == 13 || ascii == 13)
            PublicSubmitNick();
        else if (ascii == 8 && len)
            entry[len - 1] = 0;
        else if (ascii > 32 && ascii < 127 && len < 15) {
            entry[len] = (char)ascii;
            entry[len + 1] = 0;
        }
        return;
    }
    if (PublicDirectory) {
        list_focus = 1;
        if (ascii == 9) return;
    } else if (password_focus) {
        size_t n = strlen(password);
        if (ascii == 9) { password_focus = 0; list_focus = 0; }
        else if (ascii == 13) PublicJoinSelected();
        else if (ascii == 8 && n) password[n-1] = 0;
        else if (ascii >= 32 && ascii < 127 && n < sizeof(password)-1) {
            password[n] = (char)ascii; password[n+1] = 0;
        }
        return;
    }
    if (ascii == 9) {
        list_focus = !list_focus;
        return;
    }
    if (key == 13 || ascii == 13) {
        if (list_focus)
            PublicJoinSelected();
        else if (len && (!ViewPending[0] || refresh_pending())) {
            char local[224];
            queue_command(entry);
            if (entry[strspn(entry, " ")] != '/') {
                sprintf(local, "%.15s>%s", ChatNick, entry);
                PublicAppendChat(local);
                PublicLegacyChat(local);
            }
            entry[0] = 0;
        }
    } else if (key == 72 || key == 80 || key == 73 || key == 81) {
        int delta = key == 72 ? -1 : key == 80 ? 1 : key == 73 ? -GAME_ROWS : GAME_ROWS;
        if (list_focus)
            select_row(cursor + delta);
        else
            PublicChatTop = clamp(PublicChatTop + delta, PublicChatCount - CHAT_ROWS);
    } else if (list_focus && (key == 71 || key == 79)) {
        select_row(key == 71 ? 0 : PublicGameCount - 1);
    } else if (!list_focus && ascii == 8 && len)
        entry[len - 1] = 0;
    else if (!list_focus && ascii >= 32 && ascii < 127 && len < sizeof(entry) - 1) {
        entry[len] = (char)ascii;
        entry[len + 1] = 0;
    }
}
void PublicLobbyClick(int x, int y) {
    int start = PublicDirectory ? 23 : 79;
    int rows = PublicDirectory ? 14 : GAME_ROWS;
    if (!PublicDirectory && y >= 181 && y <= 192 && x >= 69 && x < 131) {
        password_focus = 1; list_focus = 0; return;
    }
    password_focus = 0;
    if (x < 5 || x >= 231)
        return;
    if (y >= start && y < start + 8 * rows) {
        int i = PublicGameTop + (y - start) / 8;
        NetMillis now = NetTicks();
        list_focus = 1;
        if (i < PublicGameCount) {
            unsigned long id = tables[table][i].id;
            select_row(i);
            if (last_click && now - last_click <= double_click_time() && clicked_id == id) {
                PublicJoinSelected();
                last_click = 0;
            } else {
                last_click = now;
                clicked_id = id;
            }
        }
    } else if (x <= 229 && y >= 57 && y <= 65) {
        list_focus = 0;
        last_click = 0;
    }
}
/* Details arrive as an atomic snapshot for one selected game. */
static void detail_line(const char *s) {
    while (*s && detail_pending < 48) {
        size_t n = strlen(s);
        char *row = details[1 - detail_table][detail_pending++];
        if (n > WIDTH) n = WIDTH;
        memcpy(row, s, n);
        row[n] = 0;
        s += n;
    }
}

void PublicDrawLobby(int blink) {
    int i;
    size_t len = strlen(entry);
    char shown[WIDTH + 2];
    if (PublicGameInfo) {
        for (i = 0; i < INFO_ROWS && PublicDetailTop + i < PublicDetailCount; ++i)
            PublicDrawText(7, 15 + 8 * i, 221, details[detail_table][PublicDetailTop + i]);
        return;
    }
    if (PublicDirectory) {
        PublicDrawText(7,14,163,PublicWaiting ? "GAME                   P   VER  TYPE" : "SERVER                USERS     GAMES");
        for (i=0; i<14 && PublicGameTop+i<PublicGameCount; ++i)
            PublicDrawText(7,24+i*8,PublicGameTop+i==cursor ? 223 : 221,tables[table][PublicGameTop+i].display);
        if (PublicDetailCount) {
            for (i=0; i<5 && PublicDetailTop+i<PublicDetailCount; ++i)
                PublicDrawText(7,138+i*8,217,details[detail_table][PublicDetailTop+i]);
        } else if (cursor>=0) {
            const struct GameRow *r=&tables[table][cursor];
            for (i=0; i<4 && i*WIDTH < (int)strlen(r->name); ++i) {
                sprintf(shown,"%.*s",WIDTH,r->name+i*WIDTH);
                PublicDrawText(7,138+i*8,217,shown);
            }
            PublicDrawText(7,174,217,r->summary);
        }
        return;
    }
    if (PublicNickRequired) {
        const char *message = "YOU NEED TO CHANGE YOUR NICKNAME.";
        if (PublicNickRequired == NICK_SUBMITTED)
            message = "CHECKING NICKNAME...";
        else if (PublicNickRequired == NICK_REJECTED)
            message = "NICKNAME UNAVAILABLE. TRY AGAIN.";
        PublicDrawText(7, 16, 221, message);
        PublicDrawText(7, 29, 221, "NEW NICK:");
        sprintf(shown, "%s%s", entry, blink && PublicNickRequired != NICK_SUBMITTED ? "_" : "");
        PublicDrawText(67, 29, 221, shown);
        return;
    }
    {
        int n = (int)strlen(password);
        if (n > 6) n = 6;
        memset(shown,'*',n);
        shown[n] = 0;
        if (password_focus && blink) strcat(shown,"_");
        PublicDrawText(69,184,217,"PW:");
        PublicDrawText(88,184,221,shown);
    }
    for (i = 0; i < CHAT_ROWS && PublicChatTop + i < PublicChatCount; ++i)
        PublicDrawText(7, 15 + 8 * i, 221, history[(chat_first + PublicChatTop + i) % HISTORY]);
    {
        int editing = !list_focus && !password_focus;
        int visible = WIDTH - editing;
        sprintf(shown, "%s%s", entry + (len > visible ? len - visible : 0), editing && blink ? "_" : "");
    }
    /* Match the original send box's inset and offset shadow. */
    PublicDrawText(9, 60, 223, shown);
    PublicDrawText(8, 59, 221, shown);
    PublicDrawText(7, 70, 163, "GAME                   P   VER   ST");
    for (i = 0; i < GAME_ROWS && PublicGameTop + i < PublicGameCount; ++i)
        PublicDrawText(7, 80 + i * 8, PublicGameTop + i == cursor ? 223 : 221,
                       tables[table][PublicGameTop + i].display);
    if (cursor >= 0 && !PublicDetailCount) {
        const struct GameRow *r = &tables[table][cursor];
        const char *name = r->name;
        for (i = 0; *name; ++i) {
            size_t n = strlen(name);
            if (n > WIDTH) n = WIDTH;
            memcpy(shown, name, n);
            shown[n] = 0;
            PublicDrawText(7, 132 + i * 8, 217, shown);
            name += n;
        }
        PublicDrawText(7, 132 + i * 8, 217, r->summary);
    } else {
        for (i = 0; i < DETAIL_ROWS && PublicDetailTop + i < PublicDetailCount; ++i)
            PublicDrawText(7, 132 + i * 8, 217, details[detail_table][PublicDetailTop + i]);
    }
}

void PublicPollLobby(void) {
    NetMillis now = NetTicks();
    if (ClassicLobby)
        PublicGameInfo = 0;
    CartPoll();
    DirectPoll();
    if (PublicDirectory && cursor>=0 && !PublicDetailCount && !ViewPending[0] && now-refresh>=500) {
        sprintf(ViewPending,"DETAIL %lu",tables[table][cursor].id);
        refresh=now;
    }
    if (PublicDirectory && !ViewPending[0] && now-refresh>=30000) {
        queue_command("ALIVE");
        refresh=now;
    }
    if (!PublicDirectory && PublicInLobby && admitted && !ClassicLobby && !ViewPending[0] && now - refresh >= 2000) {
        if (cursor >= 0)
            sprintf(ViewPending, "/ROOMS %lu", tables[table][cursor].id);
        else
            strcpy(ViewPending, "/ROOMS");
        refresh = now;
    }
}
void PublicDirectoryButton(int refresh) {
    picking = 0;
    queue_command(refresh ? "R" : PublicWaiting ? "SERVERS" : "WAITING");
}

extern int DirectApply(void);
int PublicApplySwitch(void) {
    unsigned char launch=CmdLineNetPlay;
    if (PublicSwitchPending==2) {PublicSwitchPending=0; return DirectApply();}
    PublicSwitchPending=0;
    if (PublicLaunch(next_uri)!=1) return 0;
    strcpy(TCPIPAddress,CmdLineTCPIPAddress);
    TCPIPPortNum=PublicLinkPort;
    CmdLineNetPlay=launch;
    NetServer=0;
    return 41;
}

extern int DirectView(const char *);
void PublicView(const char *s) {
    extern void CartAdmissionPolicy(int),CartCheckJoin(const char *,int);
    if (!strncmp(s,"CAPS JOINROM=",13) || !strcmp(s,"CAPS")) {
        CartAdmissionPolicy(!strcmp(s,"CAPS JOINROM=1"));
        CartCaps(); return;
    }
    if (!strncmp(s,"VERIFYROM ",10) && (s[10]=='0'||s[10]=='1') && s[11]==' ') {
        CartCheckJoin(s+12,s[10]=='1');return;
    }
    if (DirectView(s)) return;
    if (!strcmp(s, "GICAP")) {
        gameinfo_capable = 1;
        return;
    }
    if (!PublicInLobby && !ClassicLobby && !strcmp(s, "GI")) {
        detail_pending = 0;
        reading_gameinfo = 1;
        return;
    }
    if (reading_gameinfo && !strncmp(s, "GI:", 3)) {
        detail_line(s + 3);
        return;
    }
    if (reading_gameinfo && !strcmp(s, "GI.")) {
        reading_gameinfo = 0;
        PublicDetailTop = 0;
        PublicDetailCount = detail_pending;
        detail_table = 1 - detail_table;
        PublicGameInfo = 1;
        return;
    }
    if (PublicDirectory && s[0]=='M') {
        PublicWaiting=s[1]=='1';
        cursor=-1; PublicGameTop=0; list_focus=1;
        PublicDetailTop=PublicDetailCount=reading_details=0;
        return;
    }
    if (PublicDirectory && *s=='@' && picking) {
        picking=0;
        if (strlen(s+1)<sizeof(next_uri)) {
            strcpy(next_uri,s+1);
            PublicSwitchPending=1;
        }
        return;
    }
    if (*s == 'N') {
        copy_text((char *)ChatNick, s + 1, 16);
        return;
    }
    if (!strcmp(s, "I") || !strcmp(s, "L")) {
        PublicInLobby = 1;
        if (PublicGameInfo || reading_gameinfo)
            PublicDetailTop = PublicDetailCount = PublicGameInfo = reading_gameinfo = 0;
        admitted = *s == 'L';
        if (!admitted) {
            PublicNickRequired = PublicNickRequired ? NICK_REJECTED : NICK_REQUIRED;
            entry[0] = 0;
            if (!ClassicLobby)
                ViewPending[0] = 0;
        } else if (PublicNickRequired) {
            PublicNickRequired = 0;
            entry[0] = 0;
        }
        list_focus = 0;
        refresh = NetTicks() - 2000;
        if (admitted && link_join[0]) {
            queue_command(link_join);
            link_join[0] = 0;
        }
    } else if (!strcmp(s, "J")) {
        PublicInLobby = 0;
        PublicGameInfo = reading_gameinfo = 0;
        PublicNickRequired = 0;
        collecting = 0;
        last_click = 0;
        if (refresh_pending())
            ViewPending[0] = 0;
    } else if (!strcmp(s, "C")) {
        pending_count = 0;
        collecting = 1;
    } else if (collecting && *s == '+' && pending_count < MAX_GAMES) {
        char line[512], *parts[6], *next;
        int i;
        struct GameRow *r = &tables[1 - table][pending_count];
        copy_text(line, s + 1, sizeof(line));
        parts[0] = line;
        for (i = 1; i < 6; ++i) {
            next = strchr(parts[i - 1], '\t');
            if (!next)
                break;
            *next = 0;
            parts[i] = next + 1;
        }
        if (i < 5)
            return;
        r->id = strtoul(parts[0], &next, 10);
        if (!*parts[0] || *next)
            return;
        copy_text(r->name, parts[1], sizeof(r->name));
        sprintf(r->summary, "%.9s  %.5s  %.3s  %.7s", parts[4], i == 6 ? parts[5] : "", parts[2], parts[3]);
        sprintf(r->display, "%-22.22s %-3.3s %-5.5s %c", parts[1], parts[2],
                i == 6 ? parts[5] : "", *parts[3]);
        if (PublicDirectory) {
            copy_text(r->summary, parts[4], sizeof(r->summary));
            if (!PublicWaiting) {
                char users[10];
                char *total = i == 6 ? strchr(parts[5], '/') : NULL;
                if (total) {
                    *total++ = 0;
                    sprintf(users,"%.4s/%.4s",parts[2],parts[5]);
                } else {
                    sprintf(users,"%.4s",parts[2]);
                }
                sprintf(r->display,"%-21.21s %-9s %.4s",parts[1],users,total ? total : "-");
            }
            else sprintf(r->display,"%-22.22s %-3.3s %-5.5s %.3s",parts[1],parts[2],i==6?parts[5]:"",parts[3]);
        }
        ++pending_count;
    } else if (collecting && !strcmp(s, "E")) {
        int i, old = cursor;
        unsigned long id = old < 0 ? 0 : tables[table][old].id;
        table = 1 - table;
        PublicGameCount = pending_count;
        cursor = -1;
        collecting = 0;
        PublicGameTop = clamp(PublicGameTop, PublicGameCount - (PublicDirectory ? 14 : GAME_ROWS));
        for (i = 0; old >= 0 && i < PublicGameCount; ++i)
            if (tables[table][i].id == id) {
                cursor = i;
                break;
            }
        if (cursor < 0)
            PublicDetailCount = PublicDetailTop = 0;
    } else if (*s == 'D' && cursor >= 0) {
        detail_id = strtoul(s + 1, NULL, 10);
        reading_details = detail_id == tables[table][cursor].id;
        detail_pending = 0;
        if (reading_details && !PublicDirectory)
            detail_line(tables[table][cursor].name);
    } else if (*s == ':' && reading_details) {
        detail_line(s + 1);
    } else if (!strcmp(s, "d") && reading_details) {
        reading_details = 0;
        if (cursor >= 0 && tables[table][cursor].id == detail_id) {
            detail_table = 1 - detail_table;
            PublicDetailCount = detail_pending;
            PublicDetailTop = clamp(PublicDetailTop, PublicDetailCount - (PublicDirectory ? 5 : DETAIL_ROWS));
        }
    }
}

/* Accept a single URI, never pass URL components to the legacy option parser. */
int PublicLaunch(const char *command) {
    char uri[360], *p, *path, *port = NULL, *end;
    size_t n;
    unsigned long value;
    int udp = 0;
    while (*command == ' ')
        command++;
    if (*command == '"')
        command++;
    if (_strnicmp(command, "zsnes://", 8) != 0)
        return 0;
    command += 8;
    n = strcspn(command, "\" ");
    if (!n || n >= sizeof(uri) || (command[n] && strcmp(command + n, "\"")))
        return -1;
    memcpy(uri, command, n);
    uri[n] = 0;
    path = strchr(uri, '/');
    if (path)
        *path++ = 0;
    p = uri;
    if (*p == '[') {
        char *close = strchr(++p, ']');
        if (!close)
            return -1;
        *close++ = 0;
        if (*close && *close != ':')
            return -1;
        if (*close)
            port = close + 1;
    } else {
        port = strchr(p, ':');
        if (port)
            *port++ = 0;
    }
    if (!*p || strlen(p) > 253)
        return -1;
    for (end = p; *end; end++)
        if (!isalnum((unsigned char)*end) && !strchr(".-:%", *end))
            return -1;
    value = 7845;
    if (port) {
        value = strtoul(port, &end, 10);
        if (!isdigit((unsigned char)*port) || *end || !value || value > 65535)
            return -1;
    }
    PublicLinkPort = value;
    if (path && *path) {
        if (strncmp(path, "game/", 5))
            return -1;
        path += 5;
        end = strchr(path, '/');
        if (end) {
            if (strcmp(end, "/udp"))
                return -1;
            *end = 0;
            udp = 1;
        }
        if (!*path || strlen(path) > 10 || strspn(path, "0123456789") != strlen(path))
            return -1;
        sprintf(link_join, "/J %s", path);
    }
    strcpy(CmdLineTCPIPAddress, p);
    CmdLineNetPlay = 1;
    NetServer = 2;
    UDPConfig = (unsigned char)udp;
    NetFilename[0] = 0;
    return 1;
}
