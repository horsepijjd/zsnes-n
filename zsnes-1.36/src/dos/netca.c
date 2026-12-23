#include "../win/netplat.h"
#include <stdio.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#include <process.h>
#include <sys/utime.h>
#define access _access
#define F_OK 0
#define utimbuf _utimbuf
#define utime _utime
#else
#include <unistd.h>
#include <utime.h>
#ifndef __DJGPP__
#include <pthread.h>
#endif
#endif
#ifndef ZSNES_OFFLINE_CA
#include <curl/curl.h>
#endif
#include <wolfssl/options.h>
#include <wolfssl/ssl.h>
#include "netca.h"
#ifdef __DJGPP__
#include "netrng.h"
#endif
#include "rootca.h"

extern int NetCryptoConfigPath(char *, size_t, const char *);
enum { CA_IDLE, CA_BUSY, CA_FAILED, CA_CURRENT, CA_UPDATED, CA_WARMUP, CA_OFFLINE, CA_CANCELLED };
#ifdef _WIN32
static volatile LONG status;
static void set_status(int value) { InterlockedExchange(&status, value); }
#elif defined(__DJGPP__)
static int status;
static void set_status(int value) { status = value; }
#else
static int status;
static void set_status(int value) { __atomic_store_n(&status, value, __ATOMIC_RELAXED); }
#endif

const char *NetCAStatus(void)
{
    static const char *const messages[] = {
        "", "CHECKING CA BUNDLE", "CA DOWNLOAD FAILED", "CACERT.PEM IS CURRENT",
        "CACERT.PEM UPDATED", "RNG WARMUP REQUIRED", "OFFLINE BUILD", "CA UPDATE CANCELLED"
    };
#ifdef _WIN32
    return messages[InterlockedCompareExchange(&status, 0, 0)];
#elif defined(__DJGPP__)
    return messages[status];
#else
    return messages[__atomic_load_n(&status, __ATOMIC_RELAXED)];
#endif
}

/* The managed store, in this order: CACERT.PEM in the configuration directory (where downloads
   go; on DOS CACERT.BAK while an interrupted update left only the backup), CACERT.PEM in the
   program's directory when that is another directory, else the built-in snapshot (rootca.h).
   Builds without curl (ZSNES_OFFLINE_CA) use the same order. */
enum { ROOTS_BUILTIN, ROOTS_CONFIG, ROOTS_BACKUP, ROOTS_PROGRAM };
static int failed_source = -1;  /* a CACERT.PEM that wolfSSL could not load, until one loads */

#ifdef __DJGPP__
extern char **__crt0_argv;
#endif

static int program_path(char *out, size_t size)
{
    char exe[1024], *p, *last = NULL;
    size_t length;
#ifdef _WIN32
    DWORD got = GetModuleFileNameA(NULL, exe, sizeof exe);
    if (!got || got >= sizeof exe) return 0;
#elif defined(__DJGPP__)
    if (!__crt0_argv || !__crt0_argv[0] || strlen(__crt0_argv[0]) >= sizeof exe) return 0;
    strcpy(exe, __crt0_argv[0]);
#else
    ssize_t got = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (got <= 0) return 0;
    exe[got] = 0;
#endif
    for (p = exe; *p; ++p) if (*p == '/' || *p == '\\' || *p == ':') last = p;
    if (!last) return 0;
    last[1] = 0;
    length = strlen(exe);
    if (length + sizeof "CACERT.PEM" > size) return 0;
    strcpy(out, exe);
    strcpy(out + length, "CACERT.PEM");
    return 1;
}

static int same_file_name(const char *left, const char *right)
{
#ifdef __LINUX__
    return strcmp(left, right) == 0;
#else
    for (; *left && *right; ++left, ++right) {
        int a = (unsigned char)*left, b = (unsigned char)*right;
        if (a == '\\') a = '/';
        if (b == '\\') b = '/';
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b) return 0;
    }
    return *left == *right;
#endif
}

static int managed_source(char *path, size_t size)
{
    char config[1024];
    if (NetCryptoConfigPath(config, sizeof config, "CACERT.PEM") && strlen(config) < size) {
        strcpy(path, config);
        if (access(path, F_OK) == 0) return ROOTS_CONFIG;
#ifdef __DJGPP__
        if (NetCryptoConfigPath(path, size, "CACERT.BAK") && access(path, F_OK) == 0) return ROOTS_BACKUP;
#endif
    } else {
        config[0] = 0;
    }
    if (program_path(path, size) && !same_file_name(path, config) && access(path, F_OK) == 0)
        return ROOTS_PROGRAM;
    return ROOTS_BUILTIN;
}

static int trust_builtin(WOLFSSL_CTX *context)
{
    const unsigned char *p = fallback_ca;
    size_t left = sizeof fallback_ca;
    while (left > 2) {
        unsigned int length = (p[0] << 8) | p[1];
        if (!length || length > left - 2 ||
            wolfSSL_CTX_load_verify_buffer(context, p + 2, length, WOLFSSL_FILETYPE_ASN1) != WOLFSSL_SUCCESS)
            return 0;
        p += 2 + length;
        left -= 2 + length;
    }
    return left == 0;
}

int NetCATrust(WOLFSSL_CTX *context)
{
    char path[1024];
    int source = managed_source(path, sizeof path), ok;
    if (source == ROOTS_BUILTIN) return trust_builtin(context);
    /* A CACERT.PEM that is there but cannot be loaded fails closed: it may hold fewer roots on purpose. */
    ok = wolfSSL_CTX_load_verify_locations(context, path, NULL) == WOLFSSL_SUCCESS;
    failed_source = ok ? -1 : source;
    return ok;
}

/* The Encryption window's CA ROOTS line: the managed store's source now, "fallback" when Windows
   uses it because the Windows roots could not be loaded. Checked about once a second. */
const char *NetCASource(int fallback)
{
    static char text[48];
    static unsigned calls;
    static int source = -1;
    char path[1024];
    const char *name;
    if (source < 0 || ++calls >= 60) {
        calls = 0;
        source = managed_source(path, sizeof path);
    }
    name = source == ROOTS_BACKUP ? "CACERT.BAK" : source == ROOTS_BUILTIN ? "BUILT-IN SNAPSHOT" :
           source == ROOTS_PROGRAM && !fallback && source != failed_source ? "CACERT.PEM (PROGRAM DIR)" : "CACERT.PEM";
    sprintf(text, "CA ROOTS: %s%s", name, source == failed_source ? " (BAD FILE)" : fallback ? " (FALLBACK)" : "");
    return text;
}

#ifndef ZSNES_OFFLINE_CA
#ifndef __DJGPP__
#ifdef _WIN32
static volatile LONG update_lock;
static void lock_update(void) { while (InterlockedExchange(&update_lock, 1)) Sleep(0); }
static void unlock_update(void) { InterlockedExchange(&update_lock, 0); }
#else
static pthread_mutex_t update_lock = PTHREAD_MUTEX_INITIALIZER;
static void lock_update(void) { pthread_mutex_lock(&update_lock); }
static void unlock_update(void) { pthread_mutex_unlock(&update_lock); }
#endif
static int updating, cancelled;

void NetCACancelAutomaticUpdate(void)
{
    lock_update();
    cancelled = 1;
    unlock_update();
}

static int automatic_cancelled(void)
{
    int value;
    lock_update();
    value = cancelled;
    unlock_update();
    return value;
}

static int update_progress(void *data, curl_off_t total, curl_off_t received,
                           curl_off_t to_send, curl_off_t sent)
{
    (void)data;
    (void)total;
    (void)received;
    (void)to_send;
    (void)sent;
    return automatic_cancelled();
}

static int install_bundle(const char *pending, const char *path, int manual)
{
    int installed = 0;
    lock_update();
    if (manual || !cancelled) {
#ifdef _WIN32
        installed = MoveFileExA(pending, path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
        installed = rename(pending, path) == 0;
#endif
    }
    unlock_update();
    return installed;
}
#endif

static CURLcode tls_roots(CURL *curl, void *context, void *path)
{
    (void)curl;
    (void)path;
    return NetCATrust(context) ? CURLE_OK : CURLE_SSL_CACERT_BADFILE;
}

typedef struct {
    FILE *output;
    size_t remaining;
} Download;

static size_t save_chunk(char *data, size_t size, size_t count, void *dest)
{
    Download *download = dest;
    size_t length;
    if (!size || count > download->remaining / size) return 0;
    length = size * count;
    download->remaining -= length;
    return fwrite(data, 1, length, download->output);
}

static int same_bundle(const char *left, const char *right)
{
    unsigned char a[512], b[512];
    size_t len, other;
    int same = 0;
    FILE *first = fopen(left, "rb"), *second = fopen(right, "rb");
    if (first && second) {
        do {
            len = fread(a, 1, sizeof a, first);
            other = fread(b, 1, sizeof b, second);
            same = len == other && memcmp(a, b, len) == 0;
        } while (same && len == sizeof a);
        if (ferror(first) || ferror(second)) same = 0;
    }
    if (first) fclose(first);
    if (second) fclose(second);
    return same;
}

static void update_bundle(int interval, int manual, int require_warmup)
{
    char path[1024], pending[1024], checked[1024];
#ifdef __DJGPP__
    char backup[1024];
#else
    char pending_name[32];
    static time_t retry_after;
#endif
    struct stat stamp, existing;
    struct utimbuf date;
    int has_existing, ok = 0;
    CURLcode result;
    curl_off_t remote = -1;
    long code = 0, unmodified = 0;
    WOLFSSL_CTX *validator;
    CURL *curl;
    Download download;
    if (!manual && interval == 2) return;
#ifdef __DJGPP__
    if (!NetCryptoConfigPath(path, sizeof path, "CACERT.PEM") ||
        !NetCryptoConfigPath(pending, sizeof pending, "CACERT.NEW") ||
        !NetCryptoConfigPath(checked, sizeof checked, "CACERT.TIM") ||
        !NetCryptoConfigPath(backup, sizeof backup, "CACERT.BAK")) return;
    if (access(path, F_OK) && !access(backup, F_OK)) rename(backup, path);
#else
    if (!manual && (automatic_cancelled() || time(NULL) < retry_after)) return;
#ifdef _WIN32
    sprintf(pending_name, "CACERT.NEW.%lu", (unsigned long)GetCurrentProcessId());
#else
    sprintf(pending_name, "CACERT.NEW.%lu", (unsigned long)getpid());
#endif
    if (!NetCryptoConfigPath(path, sizeof path, "CACERT.PEM") ||
        !NetCryptoConfigPath(pending, sizeof pending, pending_name) ||
        !NetCryptoConfigPath(checked, sizeof checked, "CACERT.TIM")) return;
#endif
    has_existing = stat(path, &existing) == 0;
    if (!manual && has_existing && !stat(checked, &stamp) &&
        difftime(time(NULL), stamp.st_mtime) < (interval == 1 ? 7 : 30) * 86400.0)
        return;
#ifdef __DJGPP__
    if (!DOSNetEntropyPrepare(require_warmup)) {
        set_status(CA_WARMUP);
        return;
    }
    if (NetStartup()) {
        set_status(CA_FAILED);
        return;
    }
#else
    (void)require_warmup;
    retry_after = time(NULL) + 60;
#endif
    set_status(CA_BUSY);
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        set_status(CA_FAILED);
        return;
    }
    curl = curl_easy_init();
    if (!curl) goto cleanup;
    download.output = fopen(pending, "wb");
    if (!download.output) goto cleanup;
    download.remaining = 512u * 1024u;
    curl_easy_setopt(curl, CURLOPT_URL, "https://curl.se/ca/cacert.pem");
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_3 | CURL_SSLVERSION_MAX_TLSv1_3);
    curl_easy_setopt(curl, CURLOPT_SSL_CTX_FUNCTION, tls_roots);
    curl_easy_setopt(curl, CURLOPT_SSL_CTX_DATA, path);
    curl_easy_setopt(curl, CURLOPT_CAINFO, NULL);
    curl_easy_setopt(curl, CURLOPT_CAPATH, NULL);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FILETIME, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, save_chunk);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &download);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ZSNES-N/1.39");
#ifndef __DJGPP__
    if (!manual) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, update_progress);
    }
#endif
    if (has_existing) {
        curl_easy_setopt(curl, CURLOPT_TIMECONDITION, CURL_TIMECOND_IFMODSINCE);
        curl_easy_setopt(curl, CURLOPT_TIMEVALUE_LARGE, (curl_off_t)existing.st_mtime);
    }
    result = curl_easy_perform(curl);
    if (fclose(download.output) != 0 || result != CURLE_OK) goto cleanup;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_getinfo(curl, CURLINFO_CONDITION_UNMET, &unmodified);
    if (code == 304 || unmodified) {
        set_status(CA_CURRENT);
        ok = 1;
        goto cleanup;
    }
    if (code != 200) goto cleanup;
    if (has_existing && same_bundle(path, pending)) {
        set_status(CA_CURRENT);
        ok = 1;
        goto cleanup;
    }
    validator = wolfSSL_CTX_new(wolfTLSv1_3_client_method());
    if (!validator) goto cleanup;
    ok = wolfSSL_CTX_load_verify_locations(validator, pending, NULL) == WOLFSSL_SUCCESS;
    wolfSSL_CTX_free(validator);
    if (!ok) goto cleanup;
    ok = 0;
    curl_easy_getinfo(curl, CURLINFO_FILETIME_T, &remote);
    if (remote > 0) {
        date.actime = date.modtime = (time_t)remote;
        utime(pending, &date);
    }
#ifdef __DJGPP__
    /* DOS rename does not replace an existing file. Keep a backup until the
       new bundle is installed, including on an interrupted update. */
    if (has_existing) {
        remove(backup);
        if (rename(path, backup) != 0) goto cleanup;
    }
    if (rename(pending, path) != 0) {
        if (has_existing) rename(backup, path);
        goto cleanup;
    }
    if (has_existing) remove(backup);
#else
    if (!install_bundle(pending, path, manual)) goto cleanup;
#endif
    set_status(CA_UPDATED);
    ok = 1;
cleanup:
    if (curl) curl_easy_cleanup(curl);
    curl_global_cleanup();
    remove(pending);
    if (ok) {
        FILE *file = fopen(checked, "wb");
        if (file) fclose(file);
    } else {
#ifndef __DJGPP__
        if (!manual && automatic_cancelled()) {
            set_status(CA_CANCELLED);
            return;
        }
#endif
        set_status(CA_FAILED);
    }
}

#ifdef __DJGPP__
void NetCAUpdate(int interval, int manual, int require_warmup)
{
    update_bundle(interval, manual, require_warmup);
}
#else
/* A refresh must not use up the peer's handshake timeout. */
static int begin_update(void)
{
    int available;
    lock_update();
    available = !updating;
    if (available) {
        updating = 1;
        cancelled = 0;
    }
    unlock_update();
    return available;
}
static void end_update(void)
{
    lock_update();
    updating = 0;
    unlock_update();
}
#ifdef _WIN32
static unsigned __stdcall update_worker(void *arg)
#else
static void *update_worker(void *arg)
#endif
{
    update_bundle((int)(size_t)arg, 0, 0);
    end_update();
    return 0;
}

void NetCAUpdate(int interval, int manual, int require_warmup)
{
#ifdef _WIN32
    uintptr_t worker;
#else
    pthread_t worker;
#endif
    if ((!manual && interval == 2) || !begin_update()) return;
    if (manual) {
        update_bundle(interval, 1, require_warmup);
        end_update();
        return;
    }
#ifdef _WIN32
    worker = _beginthreadex(NULL, 0, update_worker, (void *)(size_t)interval, 0, NULL);
    if (worker) {
        CloseHandle((HANDLE)worker);
        return;
    }
#else
    if (pthread_create(&worker, NULL, update_worker, (void *)(size_t)interval) == 0) {
        pthread_detach(worker);
        return;
    }
#endif
    set_status(CA_FAILED);
    end_update();
}
#endif
#else
#ifndef __DJGPP__
void NetCACancelAutomaticUpdate(void) {}
#endif
void NetCAUpdate(int interval, int manual, int require_warmup)
{
    (void)interval;
    (void)require_warmup;
    if (manual) set_status(CA_OFFLINE);
}
#endif
