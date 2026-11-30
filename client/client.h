#pragma once
#include "protocol.hpp"
#include "vector2d.hpp"
#include "net.hpp"

#include <array>
#include <string>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>


using tcp = net::ip::tcp; 
using udp = net::ip::udp;

// клиент и сервер используют общий протокол(common), а не дублируют магические байты.
// Формирование сообщений — обязанность protocol, а не клиента.Клиент не «рисует» байты руками.
// Снимок, пришедший по UDP, кладётся в cells_ под mutex: поток
// io_context пишет, поток SFML читает.
//Здесь реально два потока : сетевой(io_context::run()) пишет cells_, а поток отрисовки(SFML) читает.Поэтому нужен mutex.
//Сервер крутился на одном run(), а у клиента UI - поток отдельный.lock_guard держится ровно на время копирования вектора.
// Асинхронные обработчики захватывают self = shared_from_this(), чтобы объект не умер, пока операции в полёте.Создавать нужно через std::make_shared<GameClient>.

class GameClient : public std::enable_shared_from_this<GameClient> { //Наследование от enable_shared_from_this даёт метод shared_from_this() 
																		//— получить shared_ptr на себя изнутри методов.
public:
	GameClient(const GameClient&) = delete;				//Копирование и перемещение запрещены: внутри сокеты,
	GameClient& operator = (const GameClient&) = delete;//мьютекс, атомики, а также enable_shared_from_this (копия сломала бы владение).   
	GameClient(GameClient&&) = delete;					// Объект живёт только в shared_ptr.
	GameClient& operator = (GameClient&&) = delete;

	GameClient(net::io_context& io, const std::string& host, 
		std::uint16_t tcp_port, std::uint16_t udp_port);//Конструктор: ссылка на loop (живёт дольше клиента), адрес и два порта.

	void start();//Установить TCP-соединение, открыть UDP, начать приём.

	void set_direction(Vector2 dir);//Потокобезопасно (через post) передать направление движения.

	void stop();//Остановить клиента, закрыть сокеты.

	std::vector<CellView>cells()const;//Вернуть копию снимка мира (под cells_mutex_).
	std::uint32_t player_id() const { return player_id_.load(); }//Атомарное чтение нашего id (0 — ещё не присвоен).

	int link_state() const { return link_state_.load(); }//Состояние связи: 0/1/2. Пишет сетевой поток, читает UI — поэтому atomic<int>. Комментарий фиксирует контракт.

private:
	void do_read_header();//Читать 3-байтовый заголовок TCP-кадра.

	void do_read_body(std::uint8_t type, std::uint16_t len);//Читать тело кадра заданного типа/длины.

	void send_frame(std::vector<std::uint8_t> data);//Положить готовый кадр в очередь отправки (владение перемещением).

	void pump_write();//Насос: шлёт по одному элементу write_queue_, пока очередь не опустеет.

	void announce_udp(); //Отправить 4 байта player_id на UDP-порт сервера (чтобы сервер знал, куда слать снимки).

	void do_receive_snapshot();//Цикл приёма UDP-снимков.

	//io_context принадлежит main, клиент лишь ссылается.
	net::io_context& io_; //Ссылка (не владение!). Через post(io_, ...) UI-поток передаёт работу в сетевой поток 
							//— так write_queue_ трогает только один поток.
	tcp::socket tcp_; //TCP-сокет: команды (Join, Input) и ответы (Welcome).
	udp::socket udp_; //UDP-сокет: приём снимков мира; также отправка анонса.
	udp::endpoint server_udp_; //Адрес сервера для UDP-отправки (IP + порт), вычислен в конструкторе.
	tcp::resolver::results_type tcp_endpoints_; //Список резолвнутых endpoint'ов для async_connect.

	std::uint8_t hdr_[3]{};//Буфер заголовка: [type][len_lo][len_hi]. Живёт в объекте — безопасно для async_read.
	std::vector<std::uint8_t>body_;//Буфер тела текущего кадра. resize(len) перед чтением; живёт в объекте (не локальная).
	std::vector<std::vector<std::uint8_t>>write_queue_; //Очередь исходящих TCP-кадров. async_write ссылается на front() 
														//— поэтому буферы должны жить в объекте, а не в локальных переменных.
	bool writing_ = false; //Идёт ли сейчас async_write. Не даёт запустить второй параллельно (важно для порядка TCP).

	std::array<std::uint8_t, 2048>udp_buf_{}; //Буфер приёма датаграммы. Фиксированный размер 2048 — снимок должен в него влезать. 
												//Живёт в объекте (нужен на время async_receive_from).
	bool udp_busy_ = false; //Идёт ли сейчас async_send_to анонса. Защита от наложения двух 
							//отправок (буфер bytes в shared_ptr, но флаг экономит лишние операции).
	udp::endpoint udp_from_; //Адрес отправителя последней датаграммы (заполняется async_receive_from).

	std::atomic<std::uint32_t>player_id_{ 0 };//Id игрока. Атомик достаточен: это одно слово. 0 — «ещё не присвоен».
	std::atomic<int>link_state_{ 0 }; //Состояние связи (0/1/2). Одно слово — атомика хватает.
	mutable std::mutex cells_mutex_; //Мьютекс защищает cells_. mutable, потому что блокируется и в const-методе cells().
	std::vector<CellView>cells_; //Снимок мира. Пишется сетевым потоком (под мьютексом), читается UI (под мьютексом, копией).
	Vector2 dir_{}; //Последнее направление ввода (пишется в сетевом потоке через post).
	bool stopped_ = false; //Флаг остановки. Все обработчики проверяют его и не перезапускают операции после stop().
};