#include "client.h"
#include <cstring>

GameClient::GameClient(net::io_contex& io, const std::string& host, //Конструктор принимает: io — ссылку на io_context(event loop, общий с приложением);
	std::uint16_t tcp_port, std::uint16_t udp_port)					//host — адрес сервера(строка); tcp_port — порт TCP(команды / вход);
																	//udp_port — порт UDP(снимки мира).
	: io_(io),
	tcp_(io),	//Инициализация членов: сохраняем ссылку на loop и создаём сокеты tcp::socket и udp::socket, привязанные к io_. 
	udp_(io),//Сокеты ещё не открыты — откроются позже.

	server_udp_(net::ip::make_address(host), udp_port) { //Сразу строим udp::endpoint сервера: IP из строки host + udp_port. Пригодится для async_send_to.
	tcp::resolver resolver(io); //Локальный резолвер DNS (живёт только в конструкторе).
	tcp_endpoints_ = resolver.resolver(host, std::to_string(tcp_port)); //Синхронно резолвим host:tcp_port в список endpoint'ов 
																		//(tcp::resolver::results_type) и сохраняем в член — чтобы использовать в async_connect.
}

void gameClient::start() { //Запуск клиента: установить TCP-соединениеб затем открыть UDP и начать слушать
	auto self = shared_from_this(); //GameClient управляется shared_ptr, копия self нужнаб чтоб обьект не умерб пока ассинхронные операции в полете
	net::async_connect(tcp_, tcp_endpoints_, [self](error_code ec, const tcp::endpoint&) { //Ассинхронно подключаемся к первому доступному endpoint из списка
																						// Лямбда-обработчик вызывается по завершению
		if (ec) {
			self->link_state_.store(2); // Ошибка подключени - 2 (условно нет связи) выходим
			return;
		}
		self->link_state_.store(1); // Успешно - 1 (подключен). link_state_ - атомарный, читается из UI-потока
		self->udp_.open(udp::v4()); // Открываем UDP-сокет (IPv4)
		self->udp_.bind(udp::endpoint(udp::v4(), 0)); // Приём без bind (эфимерный порт (0 = выбери свободный) на Windows завершается ошибкой, обработчик выходит
														// и больше не слушает. Сервер шлёт снимок в пустоту: нет ни игрока, ни еды.
		self->send_frame(protocol::make_join()); //Формируем ТСР кадр "join"(запрос на подключение к игре) и ставим в очередь отправки
		self->do_read_header();// Запускаем ассинхронное чтение заголовка первого ответа сервера
		self->do_receive_snapshot(); // Запускаем цикл приема UDP снимков
	});
}

void GameClient::stop() { //Флаг остановки(атомарный) - все обработчики проверяют его и не перезапускают операции
	stopped_ = true;
	error_code ec;
	tcp._closed(ec);   //Закрываем оба сокета. ес - чтобы не бросать исключения. Незавершенные ansync-операции получат operation_aborted
	udp_.closed(ec);
}

void GameClient::set_direction(Vector2 dir) { //Вызывается из UP потока: передать направление движения
		
	net::post(io_, [self = shared_from_this(), dir] {// post переносит работу на поток run(). Копия shared_ptr удерживает клиента,
													// даже если окно уже начало закрываться и локальных ссылок не осталось.
		self->dir_ = dir; //сохраняем последнее направление
		if (self->player_id_.load() == 0 || self->stopped_) { //пока сервер не прислал Welcome или клиент остановлен - ничего не шлём
			return;
		}
				
		if (self->write_queue_.size() < 2) { // Не копим кадры быстрее, чем сокет успевает унести. Лишний ввод				
			self->send_frame(protocol::make_input(dir)); // заменяется следующим положением мыши, протокол это переживёт.	
		}
		
		self->announce_udp(); //После ввода повторяем UDP анонс: сообщаем серверу наш player_id + UDP-endpoint. UDP ненадежен, поэтому повторяем
		});
}

std::vector<CellView> GameClient::cells() const { //Потокобезопасное чтениетекущего снимка мира( копия вектора под мьютексом) 
	std::lock_guard<std::mutex> lock(cells_mutex_); //UI поток вызывает это для отрисовки, пока сетевой поток пишет
	return cells_;
}

void GameClient::send_frame(std::vector<std::uint8_t> data) { //Кладем байты в очередь отправки(перемещением, без копии)
	write_queue_.push_back(std::move(data));
	if (!writing_) {  //Если отправка сейчас не идет - запускаем нанос записи. 
		pump_write(); //Если идет - новый кадр подхватится после завершения текущей
	}
}

void GameClient::pump_write() {				//Нечего слать или клиент остановлен - сбрасываем флаг и выходим
	if (write_queue_.empty() || stopped_) {
		writing_ = false;
		return;
	}
	writing_ = true; // помечаем, что запись в процессе

	auto self = shared_from_this(); //Ассинхронная запись первого элемента очереди
		
	net::async_write(	// Очередь хранит байты в поле, не в локальной string, которая умерла бы
		tcp_, net::buffer(write_queue_.front()),// до завершения async_write. Захват self удерживает и очередь, и сокет.

		[self](error_code ec, std::size_t) { 
			if (ec || self->stopped_) {		//по завершении: ошибка или стоп - сбрасываем флаг и выходим
				self->writing_ = false;
				return;
			}
			self->write_queue_.erase(self->write_queue_.begin()); //Успех → удаляем отправленный кадр из головы очереди и запускаем следующий. 
			self->pump_write();//Так реализован последовательный конвейер отправки (в TCP важен порядок).
		});
}

void GameClient::announce_udp() {	//Не отправляем, если клиент остановлен или UDP-сокет не открыт.
	if (stopped_ || !udp_.is_open()) {
		return;
	}
	const std::uint32_t id = player_id_.load(); //Нет id (ещё не было Welcome) или уже идёт отправка (udp_busy_) — выходим. 
		if (id == 0 || udp_busy_) {				//Это защита от наложения двух async_send_to.
		return;
	}
	udp_busy_ = true; // помечаем отправку в процессе

	auto bytes = std::make_shared<std::array<std::uint8_t, 4>>(); //Готовим 4 байта player_id в shared_ptr-буфере. 
		std::memcpy(bytes->data(), &id, 4);		//shared_ptr нужен, чтобы буфер жил до завершения async-отправки (захватывается в лямбду).

	auto self = shared_from_this();							//Шлём 4 байта на server_udp_. В лямбде захватываем bytes (жизнь буфера) и self (жизнь клиента). 
		udp_.async_send_to(net::buffer(*bytes), server_udp_, //По завершении снимаем udp_busy_.
		[self, bytes](error_code, std::size_t) {
		self->udp_busy_ = false;							//Ошибку игнорируем — UDP ненадёжен, повтор будет при следующем вводе.
		});
}

void GameClient::do_read_header() {		//Стоп — не начинаем чтение.
	if (stopped_) {
		return;
	}
	auto self = shared_from_this(); //Читаем ровно 3 байта заголовка в поле hdr_ (массив из 3 байт): [type][len_lo][len_hi]
	net::async_read(tcp_, net::buffer(hdr_, 3), [self](error_code ec, std::size_t) {
		if (ec) {		//Ошибка чтения — выходим (соединение, вероятно, закрыто).
			return;
		}
		const std::uint8_t type = self->hdr_[0];		//Разбираем заголовок: тип сообщения и длина тела (little-endian, 16 бит).
		const std::uint16_t len = static_cast<std::uint16_t>(self->hdr_[1] | (self->hdr_[2] << 8));
		if (len > protocol::kMaxBody) {	//Защита от мусора/атаки: тело не больше kMaxBody. Иначе прекращаем (не выделяем гигантский буфер).
			return;
		}
		self->do_read_body(type, len); //Переходим к чтению тела.
		});
}

void GameClient::do_read_body(std::uint8_t type, std::uint16_t len) {//Готовим буфер тела нужного размера (поле body_, не локальная — 
	body_.resize(len);												//чтобы жить до конца async-чтения).

	auto finish = [this, type] { //Лямбда «завершение обработки кадра». Захватывает this и type. 
									//Вызывается после успешного чтения (или сразу, если len == 0).
		if (static_cast<protocol::TcpMsgType>(type) == protocol::TcpMsgType::Welcome) { //Если тип — Welcome: 
			if (auto id = protocol::read_welcome(body_)) {				//парсим тело, получаем наш player_id_, сохраняем атомарно и сразу шлём UDP-анонс 
				player_id_.store(*id);									// (теперь сервер знает, куда слать снимки).
				announce_udp();
			}
		}
		do_read_header(); //В любом случае продолжаем читать следующий заголовок — цикл «заголовок → тело → заголовок…».
		};
	if (len == 0) {	//Пустое тело — нечего читать, сразу обрабатываем и идём дальше.
		finish();
		return;
	}
	auto self = shared_from_this();		//Асинхронно читаем len байт в body_. Захватываем self (жизнь) и finish (обработчик). По успеху — finish().
	net::async_read(tcp_, net::buffer(body_), [self, finish](error_code ec, std::size_t) {
		if (ec) {
			return;
		}
		finish();
		});
}

void GameClient::do_receive_snapshot() {		//Стоп — цикл приёма не перезапускаем.
	if (stopped_) {
		return;
	}
	auto self = shared_from_this();		//Асинхронно принимаем UDP-датаграмму в udp_buf_ (поле-массив), адрес отправителя — в udp_from_.
	udp_.async_receive_from(net::buffer(udp_buf_), udp_from_, [self](error_code ec, std::size_t n) {
		if (ec) {		//Ошибка: если это operation_aborted (сокет закрыли) или клиент остановлен — тихо выходим. 
			if (ec == net::error::operation_aborted || self->stopped_) {//Иначе — пробуем снова (временные сетевые ошибки не должны убивать цикл).
				return;
			}
			self->do_receive_snapshot();
			return;
		}
		if (auto snap = protocol::read_snapshot(self->udp_buf_.data(), n)) {//Пытаемся распарсить снимок мира из n байт. 
			std::lock_guard<std::mutex> lock(self->cells_mutex_);			//Если валиден — под мьютексом заменяем cells_ (перемещением). 
			self->cells_ = std::move(*snap);								// Некорректные датаграммы молча игнорируются.
		}
		self->do_receive_snapshot(); //Перезапускаем приём — бесконечный цикл до stop().
		});
}
