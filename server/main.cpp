#include "net.hpp"
#include "protocol.hpp"
#include "tcp_session.h"
#include "udp_server.h"
#include "world.hpp"

#include <chrono>
#include <iostream>
#include <memory>

namespace {

constexpr std::uint16_t tcpPort = 9002;   
constexpr std::uint16_t udpPort = 9003;
constexpr int tickRate = 30;              
constexpr float dt = 1.f / tickRate;     // шаг симуляции в секундах

constexpr std::size_t maxCellsInPacket = 120;

}  

// Потоков один. io.run() вызывается один раз, и все обработчики (приём клиента,
// чтение ввода, тик мира) выполняются по очереди, никогда одновременно.
class GameServer {
public:
    explicit GameServer(net::io_context& io)
        : acceptor_(io, tcp::endpoint(tcp::v4(), tcpPort)),   // open + bind + listen
          timer_(io),
          udp_(io, udpPort) {}

    void start() {
        udp_.start();
        do_accept();
        next_tick_ = std::chrono::steady_clock::now();
        do_tick();
    }

private:
    void do_accept() {
        acceptor_.async_accept([this](error_code ec, tcp::socket socket) {
            if (ec == net::error::operation_aborted) {
                return;
            }
            if (!ec) {
                std::make_shared<TcpSession>(std::move(socket), world_, udp_)->start();
            }
            do_accept();   
        });
    }

    void do_tick() {
        next_tick_ += tickPeriod;
        timer_.expires_at(next_tick_);
        timer_.async_wait([this](error_code ec) {
            if (ec) {
                return;   
            }
            world_.tick(dt);   // двигает игроков, съедает еду, спавнит новую

            auto cells = world_.snapshot();
            if (cells.size() > maxCellsInPacket) {
                cells.resize(maxCellsInPacket);
            }
            udp_.broadcast(protocol::make_snapshot(cells));

            do_tick();
        });
    }

    static constexpr auto tickPeriod = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(1.0 / tickRate));

    tcp::acceptor acceptor_;
    net::steady_timer timer_;
    std::chrono::steady_clock::time_point next_tick_;
    World world_;
    UdpServer udp_;
};

int main() {
    try {
        net::io_context io;
        GameServer server(io);
        server.start();

        std::cout << "agar_server: TCP " << tcpPort << ", UDP " << udpPort
                  << ", " << tickRate << " тиков/с. Ctrl+C - остановить.\n";
        io.run();   
    } catch (const std::exception& ex) {
        std::cerr << "Ошибка: " << ex.what() << '\n';
        return 1;
    }
    return 0;
}
