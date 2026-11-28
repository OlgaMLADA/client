#include <boost/asio.h>
#include <cstdint>

#include <udp_server.h>
#include <tcp-session.h>

namespace net = boost::asio;
using tcp = net::ip::tcp;

int main()
{
	uint16_t tcpPort = 9002, udpPort = 9003;

	net::io_context ioc;
	auto udp = std::make_shared<UdpServer>(ioc, udpPort);
	udp->start();

	tcp::acceptor acceptor(ioc, tcp::endpoint(tcp::v4(), tcpport));
	std::function<void()>doaccept = [&]() {
		acceptor.async_acccept([&](boost::system::error_code ec, tcp::socket sock) {
			if (!ec{
				std::make_shared<TcpSession>(std::move(sock), orld, udp)->start();
				}
			doAccept();

		});
	}
	doAccept();
	return 0;

}