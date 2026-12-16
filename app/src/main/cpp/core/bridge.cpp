#include "bridge.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

namespace core {

namespace {

int g_BridgeSock = -1;
pthread_mutex_t g_QueueMutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t g_QueueCond = PTHREAD_COND_INITIALIZER;
std::vector<std::string> g_SendQueue;

} // namespace

void SendBridgeLog(const std::string& msg) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return;
    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(BRIDGE_PORT);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) == 0) {
        std::string line = "LOG:" + msg + "\n";
        send(sock, line.c_str(), line.size(), 0);
    }
    close(sock);
}

void EnsureBridgeConnected() {
    if (g_BridgeSock >= 0) return;
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return;
    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(BRIDGE_PORT);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) == 0) {
        g_BridgeSock = sock;
        const char* hello = "LOG:[NativeMod] ESP + Kitty + A64Hook aktif!\n";
        send(g_BridgeSock, hello, strlen(hello), MSG_NOSIGNAL);
    } else {
        close(sock);
    }
}

bool IsBridgeConnected() {
    return g_BridgeSock >= 0;
}

void BridgeSendLine(const std::string& line) {
    EnsureBridgeConnected();
    if (g_BridgeSock < 0) return;
    std::string out = line + "\n";
    ssize_t n = send(g_BridgeSock, out.c_str(), out.size(), MSG_NOSIGNAL);
    if (n <= 0) {
        close(g_BridgeSock);
        g_BridgeSock = -1;
    }
}

void QueueBridgeLines(const std::vector<std::string>& lines) {
    pthread_mutex_lock(&g_QueueMutex);
    if (g_SendQueue.size() > 16) g_SendQueue.clear();
    for (const auto& l : lines) g_SendQueue.push_back(l);
    pthread_cond_signal(&g_QueueCond);
    pthread_mutex_unlock(&g_QueueMutex);
}

void WaitAndFlushBridgeQueue(long waitMs, int activeHooks, size_t activePatches) {
    std::vector<std::string> pending;
    pthread_mutex_lock(&g_QueueMutex);
    if (g_SendQueue.empty()) {
        struct timespec wakeTs{};
        clock_gettime(CLOCK_REALTIME, &wakeTs);
        long addNs = waitMs * 1000000L;
        wakeTs.tv_sec += addNs / 1000000000L;
        wakeTs.tv_nsec += addNs % 1000000000L;
        if (wakeTs.tv_nsec >= 1000000000L) {
            wakeTs.tv_sec += 1;
            wakeTs.tv_nsec -= 1000000000L;
        }
        pthread_cond_timedwait(&g_QueueCond, &g_QueueMutex, &wakeTs);
    }
    pending.swap(g_SendQueue);
    pthread_mutex_unlock(&g_QueueMutex);

    if (!pending.empty()) {
        std::string combined;
        for (size_t i = 0; i < pending.size(); ++i) {
            combined += pending[i];
            if (i + 1 < pending.size()) combined += '\n';
        }
        BridgeSendLine(combined);
    } else {
        static int hbTicks = 0;
        if (++hbTicks >= 120) { // ~3s
            hbTicks = 0;
            char hb[96];
            snprintf(hb, sizeof(hb), "LOG:[NativeMod] Aktif (hooks=%d, patches=%zu)",
                     activeHooks, activePatches);
            BridgeSendLine(hb);
        }
    }
}

} // namespace core
