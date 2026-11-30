#pragma once

#include "net.hpp"

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

using udp = net::ip::udp;

class UdpServer {
public:
    UdpServer(net::io_context& io, std::uint16_t port);

    UdpServer(const UdpServer&) = delete;
    UdpServer& operator=(const UdpServer&) = delete;

    void start();                                           
    void expect(std::uint32_t id, net::ip::address addr);   
    void forget(std::uint32_t id);                          
    void broadcast(const std::vector<std::uint8_t>& snapshot);

private:
    void do_receive();

    struct Peer {
        net::ip::address tcp_address;   
        bool announced = false;         
        udp::endpoint endpoint;         
    };

    udp::socket socket_;
    udp::endpoint from_;                
    std::array<std::uint8_t, 64> buf_{};
    std::unordered_map<std::uint32_t, Peer> peers_;
};
