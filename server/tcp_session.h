#pragma once

#include "net.hpp"
#include "protocol.hpp"
#include "udp_server.h"
#include "world.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

using tcp = net::ip::tcp;

class TcpSession : public std::enable_shared_from_this<TcpSession> {
public:
    TcpSession(tcp::socket socket, World& world, UdpServer& udp);

    TcpSession(const TcpSession&) = delete;
    TcpSession& operator=(const TcpSession&) = delete;

    void start();

private:
    void do_read_header();
    void do_read_body(std::uint8_t type, std::uint16_t len);
    void handle_message(std::uint8_t type);
    void handle_join();
    void handle_input();
    void send_frame(std::vector<std::uint8_t> data);
    void pump_write();
    void close();

    tcp::socket socket_;
    World& world_;
    UdpServer& udp_;

    std::array<std::uint8_t, protocol::kHeaderSize> hdr_{};
    std::vector<std::uint8_t> body_;
    std::deque<std::vector<std::uint8_t>> write_queue_;
    bool writing_ = false;

    std::uint32_t player_id_ = 0;   // 0 = ещё не входил (настоящие id начинаются с 1)
    bool closed_ = false;
};
