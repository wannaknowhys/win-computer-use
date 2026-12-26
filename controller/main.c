#include "cu.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"
#include "rpc.h"

#define DEFAULT_HOST       "127.0.0.2"
#define DEFAULT_PORT       31002
#define CONTROLLER_VERSION "0.2.0"
#define MAX_FRAME          (256u * 1024u * 1024u)
#define PIPE_MAX_REQ_FRAME (256u * 1024u)
#define PIPE_MAX_RES_FRAME (32u * 1024u * 1024u)

static const char *g_host = DEFAULT_HOST;
static unsigned g_port = DEFAULT_PORT;

/* --- TCP frame io --- */

static int recv_exact(SOCKET s, void *buf, size_t len) {
    char *p = (char *)buf;
    size_t got = 0;
    while (got < len) {
        int r = recv(s, p + got, (int)(len - got), 0);
        if (r == 0) return -1; /* closed */
        if (r < 0) return -1;  /* error */
        got += (size_t)r;
    }
    return 0;
}

static int recv_frame(SOCKET s, char **out, size_t *outlen) {
    unsigned char hdr[4];
    if (recv_exact(s, hdr, 4) != 0) return -1;
    uint32_t n = (uint32_t)hdr[0] | ((uint32_t)hdr[1] << 8) |
                 ((uint32_t)hdr[2] << 16) | ((uint32_t)hdr[3] << 24);
    if (n > MAX_FRAME) return -2;              /* frame too large */
    char *buf = (char *)malloc((size_t)n + 1);
    if (!buf) return -3;
    if (n && recv_exact(s, buf, n) != 0) {
        free(buf);
        return -1;
    }
    buf[n] = 0;
    *out = buf;
    *outlen = n;
    return 0;
}

static int send_frame(SOCKET s, const char *data, size_t len) {
    unsigned char hdr[4];
    uint32_t n = (uint32_t)len;
    hdr[0] = (unsigned char)(n);
    hdr[1] = (unsigned char)(n >> 8);
    hdr[2] = (unsigned char)(n >> 16);
    hdr[3] = (unsigned char)(n >> 24);
    if (send(s, (const char *)hdr, 4, 0) != 4) return -1;
    size_t off = 0;
    while (off < len) {
        int r = send(s, data + off, (int)(len - off), 0);
        if (r <= 0) return -1;
        off += (size_t)r;
    }
    return 0;
}

/* --- Private Named Pipe transport --- */

static HANDLE g_pipe_parent = NULL;
static HANDLE g_pipe_connected = NULL;

static DWORD WINAPI pipe_parent_watch(LPVOID ignored) {
    (void)ignored;
    HANDLE events[2] = { g_pipe_parent, g_pipe_connected };
    if (WaitForMultipleObjects(2, events, FALSE, 30000) == WAIT_OBJECT_0 + 1) {
        WaitForSingleObject(g_pipe_parent, INFINITE);
    }
    ExitProcess(0);
}

static int is_valid_pipe_token(const char *s) {
    if (!s || !s[0]) return 0;
    size_t len = strlen(s);
    if (len > 64) return 0;
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        int ok = (c >= '0' && c <= '9') ||
                 (c >= 'a' && c <= 'z') ||
                 (c >= 'A' && c <= 'Z') ||
                 c == '-' || c == '_';
        if (!ok) return 0;
    }
    return 1;
}

static HANDLE open_private_pipe(const char *pipe_name, BOOL *out_elevated) {
    HANDLE token = NULL;
    HANDLE pipe = INVALID_HANDLE_VALUE;
    DWORD size = 0;
    TOKEN_ELEVATION elevation;
    BYTE user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    LPWSTR sid = NULL;
    WCHAR acl[256];
    PSECURITY_DESCRIPTOR sd = NULL;

    *out_elevated = FALSE;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return INVALID_HANDLE_VALUE;
    if (!GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) ||
        !GetTokenInformation(token, TokenUser, user, sizeof(user), &size)) {
        goto done;
    }
    *out_elevated = elevation.TokenIsElevated != 0;
    if (!ConvertSidToStringSidW(((TOKEN_USER *)user)->User.Sid, &sid)) goto done;
    /* Grant full access only to the current user SID, with Medium integrity label
       so a medium-integrity parent Node process can connect to an elevated controller. */
    if (swprintf_s(acl, 256, L"D:P(A;;GA;;;%ls)S:(ML;;NW;;;ME)", sid) < 0) goto done;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(acl, SDDL_REVISION_1, &sd, NULL)) {
        goto done;
    }
    SECURITY_ATTRIBUTES sa = { sizeof(sa), sd, FALSE };
    pipe = CreateNamedPipeA(
        pipe_name,
        PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1,
        65536,
        65536,
        0,
        &sa);
done:
    if (sd) LocalFree(sd);
    if (sid) LocalFree(sid);
    CloseHandle(token);
    return pipe;
}

static BOOL pipe_transfer(HANDLE p, void *data, DWORD n, BOOL send_mode) {
    BYTE *pos = (BYTE *)data;
    while (n > 0) {
        DWORD count = 0;
        BOOL ok = send_mode
            ? WriteFile(p, pos, n, &count, NULL)
            : ReadFile(p, pos, n, &count, NULL);
        if (!ok || count == 0) return FALSE;
        pos += count;
        n -= count;
    }
    return TRUE;
}

static BOOL pipe_send_frame(HANDLE p, const char *data, size_t n) {
    if (n == 0 || n > PIPE_MAX_RES_FRAME) return FALSE;
    DWORD len = (DWORD)n;
    return pipe_transfer(p, &len, 4, TRUE) && pipe_transfer(p, (void *)data, len, TRUE);
}

static int run_pipe_mode(const char *pipe_token, DWORD parent_pid) {
    if (!is_valid_pipe_token(pipe_token) || parent_pid == 0) {
        fprintf(stderr, "invalid --pipe or --parent-pid\n");
        return 2;
    }

    DWORD parent_sess = 0, own_sess = 0;
    g_pipe_parent = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, parent_pid);
    if (!g_pipe_parent ||
        !ProcessIdToSessionId(parent_pid, &parent_sess) ||
        !ProcessIdToSessionId(GetCurrentProcessId(), &own_sess) ||
        parent_sess != own_sess) {
        fprintf(stderr, "parent process validation failed\n");
        if (g_pipe_parent) CloseHandle(g_pipe_parent);
        return 3;
    }

    char pipe_name[128];
    sprintf_s(pipe_name, sizeof(pipe_name), "\\\\.\\pipe\\%s", pipe_token);

    BOOL elevated = FALSE;
    HANDLE pipe = open_private_pipe(pipe_name, &elevated);
    if (pipe == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "CreateNamedPipe failed: %lu\n", GetLastError());
        CloseHandle(g_pipe_parent);
        return 4;
    }

    g_pipe_connected = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g_pipe_connected || !CreateThread(NULL, 0, pipe_parent_watch, NULL, 0, NULL)) {
        CloseHandle(pipe);
        CloseHandle(g_pipe_parent);
        return 5;
    }

    ULONG peer_pid = 0;
    if ((!ConnectNamedPipe(pipe, NULL) && GetLastError() != ERROR_PIPE_CONNECTED) ||
        !GetNamedPipeClientProcessId(pipe, &peer_pid) ||
        peer_pid != parent_pid ||
        WaitForSingleObject(g_pipe_parent, 0) != WAIT_TIMEOUT) {
        CloseHandle(pipe);
        return 6;
    }
    SetEvent(g_pipe_connected);

    char hello[160];
    sprintf_s(hello, sizeof(hello),
              "{\"pid\":%lu,\"version\":\"%s\",\"elevated\":%s,\"transport\":\"pipe\"}",
              GetCurrentProcessId(),
              CONTROLLER_VERSION,
              elevated ? "true" : "false");
    if (!pipe_send_frame(pipe, hello, strlen(hello))) {
        CloseHandle(pipe);
        return 7;
    }

    DWORD len = 0;
    while (pipe_transfer(pipe, &len, 4, FALSE) && len > 0 && len <= PIPE_MAX_REQ_FRAME) {
        char *buf = (char *)malloc((size_t)len + 1);
        if (!buf || !pipe_transfer(pipe, buf, len, FALSE)) {
            free(buf);
            break;
        }
        buf[len] = 0;
        Jsb out;
        jsb_init(&out);
        int rc = rpc_handle_frame(buf, len, &out);
        free(buf);
        BOOL ok = (rc == 0) && pipe_send_frame(pipe, out.buf, out.len);
        jsb_free(&out);
        if (!ok) break;
    }

    CloseHandle(pipe);
    return 0;
}

/* --- TCP connection / server --- */

static void serve_conn(SOCKET c) {
    for (;;) {
        char *buf;
        size_t len;
        int r = recv_frame(c, &buf, &len);
        if (r == -1) break; /* closed */
        if (r == -2 || r == -3) {
            Jsb junk;
            jsb_init(&junk);
            rpc_respond_error(&junk, NULL, -32000, "frame too large");
            send_frame(c, junk.buf, junk.len);
            jsb_free(&junk);
            break;
        }
        Jsb out;
        jsb_init(&out);
        rpc_handle_frame(buf, len, &out);
        free(buf);
        send_frame(c, out.buf, out.len);
        jsb_free(&out);
    }
    closesocket(c);
}

static void make_dpi_aware(void) {
    HMODULE u = LoadLibraryW(L"user32.dll");
    if (u) {
        void (WINAPI *fn)(void) = (void (WINAPI *)(void))GetProcAddress(u, "SetProcessDPIAware");
        if (fn) fn();
        FreeLibrary(u);
    }
}

/* ---- self-restart (invoked by the "restart" RPC) ---- */

extern int controller_is_restarting(void);

int main(int argc, char **argv) {
    const char *pipe_token = NULL;
    DWORD parent_pid = 0;

    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--port") == 0) {
            g_port = (unsigned)atoi(argv[i + 1]);
        } else if (strcmp(argv[i], "--host") == 0) {
            g_host = argv[i + 1];
        } else if (strcmp(argv[i], "--pipe") == 0) {
            pipe_token = argv[i + 1];
        } else if (strcmp(argv[i], "--parent-pid") == 0) {
            parent_pid = (DWORD)strtoul(argv[i + 1], NULL, 10);
        }
    }

    make_dpi_aware();

    if (pipe_token) {
        return run_pipe_mode(pipe_token, parent_pid);
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return 1;
    }

    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) {
        fprintf(stderr, "socket failed: %d\n", WSAGetLastError());
        WSACleanup();
        return 1;
    }

    int enable = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char *)&enable, sizeof(enable));

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((unsigned short)g_port);
    sa.sin_addr.s_addr = inet_addr(g_host);

    if (bind(ls, (struct sockaddr *)&sa, sizeof(sa)) == SOCKET_ERROR) {
        fprintf(stderr, "bind %s:%u failed: %d\n", g_host, g_port, WSAGetLastError());
        closesocket(ls);
        WSACleanup();
        return 1;
    }
    if (listen(ls, 4) == SOCKET_ERROR) {
        fprintf(stderr, "listen failed: %d\n", WSAGetLastError());
        closesocket(ls);
        WSACleanup();
        return 1;
    }

    printf("controller listening on %s:%u\n", g_host, g_port);
    fflush(stdout);

    for (;;) {
        SOCKET c = accept(ls, NULL, NULL);
        if (c == INVALID_SOCKET) {
            if (WSAGetLastError() == WSAEINTR) continue;
            break;
        }
        serve_conn(c);
        if (controller_is_restarting()) {
            closesocket(ls);
            WSACleanup();
            LPWSTR cmdline = GetCommandLineW();
            STARTUPINFOW si;
            PROCESS_INFORMATION pi;
            memset(&si, 0, sizeof(si));
            si.cb = sizeof(si);
            if (CreateProcessW(NULL, cmdline, NULL, NULL, FALSE,
                               CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
            ExitProcess(0);
        }
    }

    closesocket(ls);
    WSACleanup();
    return 0;
}
