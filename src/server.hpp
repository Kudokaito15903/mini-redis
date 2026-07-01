#pragma once
#include "commands.hpp"
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <cstring>
#include <csignal>
#include <stdexcept>
#include <unordered_map>
#include <iostream>

static volatile bool g_running = true;

static void set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

struct ClientState {
    std::string rbuf, wbuf;
    bool quit = false;
};

class Server {
public:
    Server(int port, Store& store) : port_(port), handler_(store) {}

    void run() {
        signal(SIGINT,  [](int){ g_running = false; });
        signal(SIGTERM, [](int){ g_running = false; });
        signal(SIGPIPE, SIG_IGN);

        lfd_ = socket(AF_INET, SOCK_STREAM, 0);
        if (lfd_ < 0) throw std::runtime_error("socket() failed");
        int opt = 1;
        setsockopt(lfd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        set_nonblocking(lfd_);

        sockaddr_in addr{};
        addr.sin_family      = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port        = htons(port_);
        if (bind(lfd_, (sockaddr*)&addr, sizeof(addr)) < 0)
            throw std::runtime_error(std::string("bind() failed: ") + strerror(errno));
        if (listen(lfd_, 256) < 0)
            throw std::runtime_error("listen() failed");

        efd_ = epoll_create1(0);
        add_fd(lfd_, EPOLLIN);

        std::cout << "╔══════════════════════════════════════╗\n"
                  << "║        mini-redis  v1.0              ║\n"
                  << "╠══════════════════════════════════════╣\n"
                  << "║  Port : " << port_ << "                        ║\n"
                  << "║  Connect: redis-cli -p " << port_ << "          ║\n"
                  << "║  Stop : Ctrl+C                       ║\n"
                  << "╚══════════════════════════════════════╝\n";

        epoll_event evs[64];
        while (g_running) {
            int n = epoll_wait(efd_, evs, 64, 200);
            if (n < 0) { if (errno == EINTR) continue; break; }
            for (int i = 0; i < n; ++i) {
                if (evs[i].data.fd == lfd_) accept_all();
                else                        handle(evs[i].data.fd, evs[i].events);
            }
        }

        std::cout << "\nShutting down.\n";
        for (auto& [fd, _] : clients_) close(fd);
        close(lfd_); close(efd_);
    }

private:
    int port_, lfd_ = -1, efd_ = -1;
    CommandHandler handler_;
    std::unordered_map<int, ClientState> clients_;

    void add_fd(int fd, uint32_t ev_flags) {
        epoll_event ev{}; ev.events = ev_flags; ev.data.fd = fd;
        epoll_ctl(efd_, EPOLL_CTL_ADD, fd, &ev);
    }
    void mod_fd(int fd, uint32_t ev_flags) {
        epoll_event ev{}; ev.events = ev_flags; ev.data.fd = fd;
        epoll_ctl(efd_, EPOLL_CTL_MOD, fd, &ev);
    }

    void accept_all() {
        while (true) {
            sockaddr_in ca{}; socklen_t cl = sizeof(ca);
            int cfd = accept(lfd_, (sockaddr*)&ca, &cl);
            if (cfd < 0) break;
            set_nonblocking(cfd);
            clients_[cfd] = {};
            add_fd(cfd, EPOLLIN | EPOLLET);
            std::cout << "[+] " << inet_ntoa(ca.sin_addr) << ":" << ntohs(ca.sin_port) << "\n";
        }
    }

    void handle(int fd, uint32_t mask) {
        auto& st = clients_[fd];

        if (mask & EPOLLIN) {
            char buf[8192];
            while (true) {
                ssize_t n = read(fd, buf, sizeof(buf));
                if (n > 0)       st.rbuf.append(buf, n);
                else if (n == 0) { drop(fd); return; }
                else             { if (errno == EAGAIN) break; drop(fd); return; }
            }
            // Process commands
            size_t pos = 0;
            while (pos < st.rbuf.size()) {
                size_t old = pos;
                try {
                    auto toks = resp::parse_command(st.rbuf, pos);
                    if (toks.empty()) break;
                    st.wbuf += handler_.handle(toks);
                    std::string c0 = toks[0];
                    std::transform(c0.begin(), c0.end(), c0.begin(), ::toupper);
                    if (c0 == "QUIT") st.quit = true;
                } catch (const std::exception& e) {
                    st.wbuf += resp::error(e.what());
                    pos = st.rbuf.size();
                }
                if (pos == old) break;
            }
            st.rbuf.erase(0, pos);

            if (!st.wbuf.empty()) mod_fd(fd, EPOLLIN | EPOLLOUT | EPOLLET);
        }

        if (mask & EPOLLOUT) {
            while (!st.wbuf.empty()) {
                ssize_t n = write(fd, st.wbuf.data(), st.wbuf.size());
                if (n > 0)  st.wbuf.erase(0, n);
                else        { if (errno == EAGAIN) break; drop(fd); return; }
            }
            if (st.wbuf.empty()) {
                if (st.quit) { drop(fd); return; }
                mod_fd(fd, EPOLLIN | EPOLLET);
            }
        }

        if (mask & (EPOLLHUP | EPOLLERR)) drop(fd);
    }

    void drop(int fd) {
        epoll_ctl(efd_, EPOLL_CTL_DEL, fd, nullptr);
        close(fd); clients_.erase(fd);
        std::cout << "[-] fd=" << fd << "\n";
    }
};
