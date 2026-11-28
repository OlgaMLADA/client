#include "udp_server.h"

Udp::UdpServer(net::io_context& ioc, uint16_t port)
	: sock_(ioc, udp::endpoint(udp::v4(), port))
{

}

void UdpServer::start()
{
	doReceive();
}

void UdpServer::registerClient(uint16_tid, udp::endpoint ep)
{
	std::
}

void UdpServer::doReceive() //главный метод сервера
{
	auto self = shared_from_this(); //ссылка на себя самого


	sock_.async_receive_from(
		net::buffer(recv_),
		sender_,
		[self](error_code ec, std::size_t n)
		{
			if (ec == net::error::operation_aborted)
				return; //сокет закрыт, выходим
			if (ec)
			{
				self->doReceive();
				return;
			}
			if (!ec && n >= 4)
			{
				vint32_t pid;
				std::memcpy(&pid, self->recv_.data(), 4);
				self->registerClient(pid, self->sender_);

			}
			self->.doReceive();
		});
}