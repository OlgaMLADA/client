#include "client.h"

#include <SFML/Graphics.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <thread>

namespace {
    sf::Color color_for(const CellView& cell, std::uint32_t self_id) {//Выбрать цвет клетки по её типу и сравнению с нашим id.
        if (cell.kind == protocol::kKindFood) { //Еда — зелёная. Проверяется раньше id: у еды id может совпасть, но тип важнее.
            return sf::Color(120, 220, 90);
        }
        if (cell.id == self_id) { //Наш игрок — синий.
            return sf::Color(80, 160, 255);
        }
        return sf::Color(240, 120, 90); //Все остальные (чужие игроки) — оранжево-красные.
    }
}  // namespace

// Тема: графический поток только наблюдает снимок.
//
// SFML живёт в main. Сеть живёт в io_context на втором потоке. Общего мира
// Entity здесь нет: клиент не владеет клетками сервера, он рисует CellView,
// то есть значения, скопированные из UDP. Камера следует за своим id.
// Окно не является условием сетевого контракта — байты те же, что в tests
// и в server. Рисование можно выкинуть, протокол останется.

int main() {
    try {           //Всё в try: Asio/SFML могут бросить исключение — ловим и печатаем.
        net::io_context io; //Event loop для сети. Живёт в main, переживёт клиента.
        auto client = std::make_shared<GameClient>(io, "127.0.0.1", 9002, 9003); //Создаём клиента через make_shared (обязательно: enable_shared_from_this). 
                                                                                //TCP-порт 9002, UDP — 9003.
        client->start(); //Инициируем асинхронное подключение и циклы приёма. Возвращается сразу.

        // work-guard не нужен: у клиента всегда висит async_read или connect.
        // Поток крутит run, пока main не вызовет stop и io.stop.
        std::thread net_thread([&io] { io.run(); }); //Запускаем сетевой поток. work_guard не нужен: пока висит хотя бы одна async-операция 
                                                        //(connect/read/receive), run() не возвращается. 
                                                        // Захват io по ссылке — io живёт в main дольше потока.
        sf::RenderWindow window(sf::VideoMode(sf::Vector2u(960, 720)), "agar"); //Окно 960×720 с заголовком «agar».
        window.setFramerateLimit(60);   //Ограничение 60 FPS (снижает нагрузку на CPU).
        sf::View view(sf::FloatRect(sf::Vector2f(-480.f, -360.f), sf::Vector2f(960.f, 720.f))); //Камера: прямоугольник мира от (-480,-360) размером 960×720 — центр изначально в (0,0).

        sf::Font font; //Пытаемся загрузить системный шрифт. Если не удалось — has_font=false, 
        const bool has_font = font.openFromFile("C:/Windows/Fonts/segoeui.ttf"); //текст просто не рисуем (игра работает). Шрифт — деталь UI, не протокола.

        while (window.isOpen()) { //Крутимся, пока окно открыто.
            while (const auto event = window.pollEvent()) { //Забираем все накопившиеся события. На «закрыть окно» — close()                                      
                if (event->is<sf::Event::Closed>()) {       //(цикл завершится на следующей проверке isOpen).
                    window.close();                         // В SFML 3 pollEvent возвращает std::optional.
                }
            }

            const sf::Vector2i mouse = sf::Mouse::getPosition(window);//Позиция мыши в координатах окна (пиксели).
            const sf::Vector2f center(window.getSize().x * 0.5f, window.getSize().y * 0.5f);//Центр окна в пикселях.
            client->set_direction(Vector2{              //Вектор от центра к мыши — направление движения. 
                static_cast<float>(mouse.x) - center.x, //set_direction потокобезопасно постит это в io_context
                static_cast<float>(mouse.y) - center.y,
                });

            const auto cells = client->cells();//Копия снимка под мьютексом. Дальше рисуем по локальной копии — без блокировок.
            const std::uint32_t self_id = client->player_id();//Наш id (атомарно).
            sf::Vector2f camera(0.f, 0.f);          //Ищем свою клетку (совпал id и это игрок, а не еда) — центр камеры. 
            for (const CellView& cell : cells) {        //Если не нашли (снимка ещё нет / нас нет), камера в (0,0).
                if (cell.id == self_id && cell.kind == protocol::kKindPlayer) {
                    camera = sf::Vector2f(cell.x, cell.y);
                }
            }
            view.setCenter(camera);     //Ставим камеру на нашу клетку и применяем.
            window.setView(view);
            window.clear(sf::Color(28, 36, 48)); //Заливка фона тёмно-синим.

            // Сетка видна и до первого UDP-снимка: пустой мир больше не выглядит
            // как неоткрывшееся окно.
            for (int i = -4; i <= 4; ++i) {     //9 линий в каждую сторону вокруг камеры.
                const float x = camera.x + static_cast<float>(i) * 120.f; //Координаты i-й вертикальной и 
                const float y = camera.y + static_cast<float>(i) * 120.f; //горизонтальной линии (шаг 120).
                sf::RectangleShape vertical(sf::Vector2f(1.f, 960.f));
                vertical.setPosition(sf::Vector2f(x, camera.y - 480.f)); //Вертикальная линия толщиной 1, 
                vertical.setFillColor(sf::Color(50, 64, 82));           //высотой 960 (чуть больше окна), от camera.y - 480
                window.draw(vertical);

                sf::RectangleShape horizontal(sf::Vector2f(960.f, 1.f));
                horizontal.setPosition(sf::Vector2f(camera.x - 480.f, y));//Аналогично горизонтальная. Сетка «привязана»
                horizontal.setFillColor(sf::Color(50, 64, 82)); //к камере — выглядит как фон мира.
                window.draw(horizontal);
            }

            for (const CellView& cell : cells) {                
                sf::CircleShape shape(std::max(cell.radius, 4.f));//Круг радиуса из снимка, но не меньше 4 — чтобы мелкое было видно.
                shape.setOrigin(sf::Vector2f(shape.getRadius(), shape.getRadius()));//Сдвигаем origin в центр круга: setPosition тогда ставит центр, 
                                                                                    //а не левый верхний угол (у CircleShape origin по умолчанию — левый верх).
                shape.setPosition(sf::Vector2f(cell.x, cell.y));//Ставим в мировых координатах, красим по типу/владельцу, рисуем.
                shape.setFillColor(color_for(cell, self_id));
                window.draw(shape);
            }

            window.setView(window.getDefaultView());    //Переключаемся на экранные координаты — панель не должна ездить с камерой.
            sf::RectangleShape panel(sf::Vector2f(960.f, 72.f));//Полупрозрачная (alpha 220) полоса сверху.
            panel.setFillColor(sf::Color(12, 16, 24, 220));
            window.draw(panel);

            if (has_font) {
                const int link = client->link_state(); //Читаем состояние связи (0/1/2), только если шрифт есть.
                std::string status = "Нет связи с 127.0.0.1:9002. Сначала запустите agar_server.";

                //Каскад состояний — понятная диагностика для пользователя: нет TCP / нет Welcome / нет UDP-снимка / всё работает.
                if (link == 2) {
                    status = "Сервер не принял TCP. Запустите agar_server и откройте клиент снова.";
                }
                else if (link == 1 && self_id == 0) {
                    status = "TCP есть, ждём Welcome с номером игрока.";
                }
                else if (link == 1 && cells.empty()) {
                    status = "Игрок " + std::to_string(self_id) + ". Снимок мира по UDP ещё не пришёл.";
                }
                else if (link == 1) {
                    status = "Игрок " + std::to_string(self_id) + "    клетки: " + std::to_string(cells.size()) +
                        "    мышь задаёт направление";
                }
                // Конструктор sf::String от std::string читает строку как ANSI
                // текущей локали, не как UTF-8. Флаг /utf-8 кладёт в литерал
                // байты UTF-8, поэтому в SFML их нужно передать через fromUtf8.
                const sf::String line = sf::String::fromUtf8(status.begin(), status.end());
                sf::Text text(font, line, 20);  //Текст 20 pt, светлый, с отступом (16,22) — внутри панели.
                text.setFillColor(sf::Color(230, 236, 245));
                text.setPosition(sf::Vector2f(16.f, 22.f));
                window.draw(text);
            }
            window.display();   //Показываем кадр (двойная буферизация). Конец главного цикла.
        }

        // Порядок принципиален:
        //io.stop() — run() завершится, как только текущие обработчики дойдут до конца.
        //join() — дождались, что сетевой поток точно больше не работает с сокетами.
        //client->stop() — теперь безопасно закрыть сокеты из main - потока(нет гонки close vs run).
        //  Если закрыть сокеты до join, async_receive / async_write могли бы
        // обратиться к уже закрытому сокету параллельно — классическая гонка.
        io.stop();
        net_thread.join();
        client->stop();
    }
    catch (const std::exception& ex) { //Любое исключение (резолв, открытие окна, шрифт-исключения и т.п.) — 
        std::cerr << ex.what() << '\n';  //печать в stderr и код возврата 1. Успех — 0.
        return 1;
    }
    return 0;
}