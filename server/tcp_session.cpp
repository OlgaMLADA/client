#include "tcp_session.h"

#include <cmath>
#include <random>

namespace {

Vector2 random_spawn() {
    static std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> coord(-500.f, 500.f);
    return Vector2{coord(rng), coord(rng)};
}

}  

TcpSession::TcpSession(tcp::socket socket, World& world, UdpServer& udp)
    : socket_(std::move(socket)), world_(world), udp_(udp) {}

void TcpSession::start() {
    error_code ignored;
    socket_.set_option(tcp::no_delay(true), ignored);
    do_read_header();
}


void TcpSession::do_read_header() {
    auto self = shared_from_this();
    net::async_read(socket_, net::buffer(hdr_), [self](error_code ec, std::size_t) {
        if (ec) {
            self->close();   
            return;
        }
        const std::uint8_t type = self->hdr_[0];
        const std::uint16_t len =
            static_cast<std::uint16_t>(self->hdr_[1] | (self->hdr_[2] << 8));
        if (len > protocol::kMaxBody) {
            self->close();
            return;
        }
        self->do_read_body(type, len);
    });
}

void TcpSession::do_read_body(std::uint8_t type, std::uint16_t len) {
    body_.resize(len);
    if (len == 0) {
        handle_message(type);  
        return;
    }
    auto self = shared_from_this();
    net::async_read(socket_, net::buffer(body_), [self, type](error_code ec, std::size_t) {
        if (ec) {
            self->close();
            return;
        }
        self->handle_message(type);
    });
}


void TcpSession::handle_message(std::uint8_t type) {
    switch (static_cast<protocol::TcpMsgType>(type)) {
        case protocol::TcpMsgType::Join:
            handle_join();
            break;
        case protocol::TcpMsgType::Input:
            handle_input();
            break;
        case protocol::TcpMsgType::Leave:
            close();
            return;
        default:
            close();
            return;
    }
    if (!closed_) {
        do_read_header();   
    }
}

void TcpSession::handle_join() {
    if (player_id_ != 0) {
        return;   
    }
    error_code ec;
    const auto remote = socket_.remote_endpoint(ec);
    if (ec) {
        close();
        return;
    }
    player_id_ = world_.add_player(random_spawn());
    udp_.expect(player_id_, remote.address());
    send_frame(protocol::make_welcome(player_id_));
}

void TcpSession::handle_input() {
    if (player_id_ == 0) {
        return;   
    }
    auto dir = protocol::read_input(body_);
    if (!dir) {
        return;   
    }
    if (!std::isfinite(dir->x()) || !std::isfinite(dir->y())) {
        return;
    }
    world_.set_direction(player_id_, *dir);   
}

void TcpSession::send_frame(std::vector<std::uint8_t> data) {
    write_queue_.push_back(std::move(data));
    if (!writing_) {
        pump_write();
    }
}

void TcpSession::pump_write() {
    if (write_queue_.empty() || closed_) {
        writing_ = false;
        return;
    }
    writing_ = true;
    auto self = shared_from_this();
    net::async_write(socket_, net::buffer(write_queue_.front()),
                     [self](error_code ec, std::size_t) {
                         if (ec) {
                             self->writing_ = false;
                             self->close();
                             return;
                         }
                         self->write_queue_.pop_front();
                         self->pump_write();   
                     });
}


void TcpSession::close() {
    if (closed_) {
        return;   
    }
    closed_ = true;
    if (player_id_ != 0) {
        world_.remove_player(player_id_);   
        udp_.forget(player_id_);            
        player_id_ = 0;
    }
    error_code ignored;
    socket_.close(ignored);   
}
