#include "udp_server.h"

UdpServer::UdpServer(net::io_context& io, std::uint16_t port)
    : socket_(io, udp::endpoint(udp::v4(), port)) {}   

void UdpServer::start() {
    do_receive();
}

void UdpServer::expect(std::uint32_t id, net::ip::address addr) {
    peers_[id] = Peer{addr, false, {}};
}

void UdpServer::forget(std::uint32_t id) {
    peers_.erase(id);
}

void UdpServer::do_receive() {
    socket_.async_receive_from(net::buffer(buf_), from_, [this](error_code ec, std::size_t n) {
        if (ec == net::error::operation_aborted) {
            return;   
        }
        if (!ec && n == 4) {
            const std::uint32_t id = static_cast<std::uint32_t>(buf_[0]) |
                                     (static_cast<std::uint32_t>(buf_[1]) << 8) |
                                     (static_cast<std::uint32_t>(buf_[2]) << 16) |
                                     (static_cast<std::uint32_t>(buf_[3]) << 24);
            auto it = peers_.find(id);
            if (it != peers_.end() && it->second.tcp_address == from_.address()) {
                it->second.endpoint = from_;     
                it->second.announced = true;
            }
        }
        do_receive();   
    });
}

void UdpServer::broadcast(const std::vector<std::uint8_t>& snapshot) {
    for (const auto& [id, peer] : peers_) {
        if (!peer.announced) {
            continue;   /
        }
        error_code ignored;
        socket_.send_to(net::buffer(snapshot), peer.endpoint, 0, ignored);
    }
}
