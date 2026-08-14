#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"
#include "rpc.h"

#define DEFAULT_HOST "127.0.0.2"
#define DEFAULT_PORT 31002
#define MAX_FRAME    (256u * 1024u * 1024u)

static const char *g_host = DEFAULT_HOST;
static unsigned g_port = DEFAULT_PORT;

/* --- frame io --- */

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

/* --- connection / server --- */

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
    HMODULE u = LoadLibraryA("user32.dll");
    if (u) {
        void (WINAPI *fn)(void) = (void (WINAPI *)(void))GetProcAddress(u, "SetProcessDPIAware");
        if (fn) fn();
        FreeLibrary(u);
    }
}

/* ---- self-restart (invoked by the "restart" RPC) ---- */

extern int controller_is_restarting(void);

int main(int argc, char **argv) {
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--port") == 0) {
            g_port = (unsigned)atoi(argv[i + 1]);
        } else if (strcmp(argv[i], "--host") == 0) {
            g_host = argv[i + 1];
        }
    }

    make_dpi_aware();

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