// Sockets shared by lib_http.cpp (requests) and lib_socket.cpp (the threads
// that watch connections, and WebSockets).
#pragma once
#include "interp.h"
#include <atomic>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET Sock;
static const Sock NOSOCK = INVALID_SOCKET;
inline void closeSock(Sock s) { closesocket(s); }
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
typedef int Sock;
static const Sock NOSOCK = -1;
inline void closeSock(Sock s) { close(s); }
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

bool sendAll(Sock s, const std::string& d);                   // on a blocking socket
void setTimeout(Sock s, int ms);
bool waitReadable(const Sock* socks, int n, int ms, bool* ready);

void allowManyFiles();                                        // raises the limit on open connections

// Runs f on a pooled thread with room for script recursion.
void postWork(std::function<void()> f);

// Keeps a connection without using a thread until the head of a request has
// arrived, then runs ready(what was read) on a pooled thread. If the client
// leaves, stays silent or the server stops, the socket is closed and gone() runs.
void awaitRequest(Sock s, std::string buf, const std::atomic<bool>* stopping,
                  std::function<void(std::string)> ready, std::function<void()> gone);
void wakeWatchers();                                          // after `stopping` was set

// WebSockets. Messages sent before start are kept and go out then.
struct Ws;
typedef std::shared_ptr<Ws> WsP;
Value newSocket(WsP& out);                                    // lock held
void startSocket(const WsP& w, Sock s, std::string buf, bool client, const std::atomic<bool>* stopping, std::function<void()> gone);
void abandonSocket(const WsP& w);                             // the handler refused it; lock held
std::string socketAcceptKey(const std::string& key);
void initSocket(ModuleBuilder& http);                         // http.room, http.socket
