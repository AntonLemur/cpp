#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <string>
#include <vector>

// Подключаем ваш заголовок с DBManager и get_employees_list()
#include "db_manager.h"
#include "employee_service.h"
#include "photo_renderer.h"
#include "photo_viewer.h"
#include "file_picker.h"
#include "cursor_streambuf.h"
#include "messagebox.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

// Приводит строку UTF-8 (латиницу и кириллицу) к нижнему регистру для поиска
std::string to_lower_utf8(const std::string& s) {
    std::string res;
    res.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        // 1. Обычная латиница A-Z
        if (c >= 'A' && c <= 'Z') {
            res.push_back(static_cast<char>(c + 32));
        }
        // 2. Кириллица в UTF-8 (двухбайтовые последовательности)
        else if (c == 0xD0 && i + 1 < s.size()) {
            unsigned char c2 = static_cast<unsigned char>(s[i + 1]);
            if (c2 >= 0x90 && c2 <= 0x9F) { // А-П -> а-п
                res.push_back(static_cast<char>(0xD0));
                res.push_back(static_cast<char>(c2 + 0x20));
                ++i;
            } else if (c2 >= 0xA0 && c2 <= 0xAF) { // Р-Я -> р-я
                res.push_back(static_cast<char>(0xD1));
                res.push_back(static_cast<char>(c2 - 0x20));
                ++i;
            } else if (c2 == 0x81) { // Ё -> ё
                res.push_back(static_cast<char>(0xD1));
                res.push_back(static_cast<char>(0x91));
                ++i;
            } else {
                res.push_back(s[i]);
            }
        } else {
            res.push_back(s[i]);
        }
    }
    return res;
}

int main() {
    using namespace ftxui;

    // 1. Подключаемся к Firebird и получаем вектор сотрудников
    if (!DBManager::connect()) {
        return 1;
    }
    std::vector<Employee> employees = get_employees_list();

    int selected = 0;
    std::string search_query;
    std::string last_search_query; // Запоминаем последнее состояние строки поиска
    std::vector<size_t> filtered_indices;
    bool show_file_picker = false;
    bool photo_changed = false;
    bool show_msg = false;
    std::string title;
    std::string msg;
    std::function<void()> rebuild_table;
    MessageBox msg_box([&] { show_msg=false;
                             if (!filtered_indices.empty()) {
                                size_t real_idx = filtered_indices[selected];
                                auto [ok, error, value] = delete_employee(employees[real_idx].id);
                                if(ok)
                                {
                                    // Если запомнить int prev_selected = selected; перед rebuild_table(), то после удаления курсор останется ровно на следующей записи:
                                    int prev_selected = selected;
                                    employees.erase(employees.begin() + real_idx);
                                    rebuild_table();
                                    if (!filtered_indices.empty()) {
                                        selected = std::min(prev_selected, static_cast<int>(filtered_indices.size()) - 1);
                                    }
                                }
                                else
                                {
                                    show_msg=true;
                                    size_t real_idx = filtered_indices[selected];
                                    msg_box.show("Удаление",
                                                 "Не удалось удалить " + employees[real_idx].lastName + " " + employees[real_idx].firstName +
                                                     " " + employees[real_idx].middleName + "\n" + error,
                                                 MessageBoxButtons::RetryCancel,
                                                 MessageType::Error);
                                }
                             }
                           },
                       [&] { show_msg=false; }
                      );

    auto rows_container = Container::Vertical({}, &selected);

    // Функция пересборки видимых строк при изменении строки поиска
    rebuild_table = [&] {
        rows_container->DetachAllChildren();
        filtered_indices.clear();
        selected = 0;

        std::string q_lower = to_lower_utf8(search_query);

        for (size_t i = 0; i < employees.size(); ++i) {
            const auto& emp = employees[i];
            std::string full_name = emp.lastName + " " + emp.firstName + " " + emp.middleName;
            std::string sn_str = optToString(emp.sn);

            // Проверяем совпадение по ФИО (без учёта регистра) или по табельному номеру
            bool match = q_lower.empty() ||
                         (to_lower_utf8(full_name).find(q_lower) != std::string::npos) ||
                         (sn_str.find(q_lower) != std::string::npos);

            if (match) {
                filtered_indices.push_back(i);

                auto row = Renderer([&, i](bool focused) {
                    const auto& item = employees[i];
                    std::string item_name = item.lastName + " " + item.firstName + " " + item.middleName;

                    auto line = hbox({
                        text(std::to_string(item.id)) | size(WIDTH, EQUAL, 6),
                        separator(),
                        text(optToString(item.sn)) | size(WIDTH, EQUAL, 14),
                        separator(),
                        text(item_name) | flex,
                        separator(),
                        text(item.hasPhoto ? " [Да] " : " [Нет] ") | size(WIDTH, EQUAL, 8),
                    });

                    if (focused) {
                        line = line | inverted | focus;
                    }
                    return line;
                });

                rows_container->Add(row);
            }
        }
    };

    // Первоначальное заполнение таблицы всеми записями
    rebuild_table();

    // Поле живого поиска
    InputOption search_opt;
    search_opt.multiline = false;
    // search_opt.on_change = rebuild_table; // Вызывается автоматически при каждой введённой букве!
    search_opt.transform = [](InputState state) {
        if (state.focused) {
            state.element |= bgcolor(Color::Blue) | color(Color::White);
        } else {
            state.element |= bgcolor(Color::GrayLight) | color(Color::Black);
        }
        return state.element;
    };

    auto search_input = Input(&search_query, "Введите фамилию или таб. номер...", search_opt);

    // Объединяем строку поиска и таблицу в единый вертикальный контейнер фокуса
    auto main_area_container = Container::Vertical({
        search_input,
        rows_container,
    });

    // 3. Оборачиваем грид в общий макет с шапкой и подвалом
    auto layout = Renderer(main_area_container, [&] {
        // Если строка поиска изменилась (любым способом: ввод, Backspace, Delete) — пересобираем таблицу
        if (search_query != last_search_query) {
            last_search_query = search_query;
            rebuild_table();
        }

        auto header = hbox({
            text("ID") | bold | size(WIDTH, EQUAL, 6),
            separator(),
            text("Таб. номер") | bold | size(WIDTH, EQUAL, 14),
            separator(),
            text("ФИО сотрудника") | bold | flex,
            separator(),
            text("Фото") | bold | size(WIDTH, EQUAL, 8),
        });

        Element body = filtered_indices.empty()
                           ? text("Совпадений не найдено") | dim | center | flex
                           : rows_container->Render() | yframe | flex;

        return vbox({
                   text("Справочник сотрудников (Firebird)") | bold | center,
                   separator(),
                   hbox({
                       text(" Поиск: ") | bold,
                       search_input->Render() | flex,
                       search_query.empty() ? text("") : text(" [Esc — очистить] ") | dim,
                   }),
                   separator(),
                   header,
                   separator(),
                   body,
                   separator(),
                   text("Найдено: " + std::to_string(filtered_indices.size()) +
                        " из " + std::to_string(employees.size()) +
                        " | Поиск: '/' | Карточка: Enter | Выход: 'q'") | dim,
               }) |
               border;
    });

    auto screen = ScreenInteractive::Fullscreen();

    bool show_card = false;
    bool new_record = false;
    Employee current_details{};
    Element current_photo_element;

    // Буферные переменные для полей ввода
    std::string edit_last_name;
    std::string edit_first_name;
    std::string edit_middle_name;
    std::string status_message;

    // 1. Создаём поля ввода FTXUI
    InputOption input_opt;
    input_opt.multiline = false; // Запрещаем перенос строки по Enter
    input_opt.transform = [](InputState state) {
// Шпаргалка по цветам для TERM=linux в FTXUI
// Чтобы артефакты гарантированно не появлялись в голом Linux TTY, в color(...) для текста используйте только те константы,
// которые FTXUI переводит в коды 30–37 без флага bright:
//     Безопасные (без артефактов): Color::Black, Color::Red, Color::Green, Color::Yellow, Color::Blue, Color::Magenta, Color::Cyan.
//     Вызывают залипание яркости в TERM=linux: Color::White (97), Color::GrayDark (90), а также все *Light (Color::YellowLight, Color::CyanLight и т.д.).
// (Примечание: для bgcolor(...) фон в VGA физически не имеет бита яркости, поэтому bgcolor(Color::GrayLight)
// в ветке else работает безопасно и отображается как обычный светло-серый фон \033[47m).
        if (state.focused) {
            state.element |= bgcolor(Color::Blue) | color(Color::Yellow);
        } else {
            state.element |= bgcolor(Color::GrayLight) | color(Color::Black);
        }
        return state.element;
    };

    // auto input_last_name  = Input(&edit_last_name, "Введите фамилию", input_opt);
    // auto input_first_name = Input(&edit_first_name, "Введите имя", input_opt);
    // auto input_middle_name = Input(&edit_middle_name, "Введите отчество", input_opt);

    auto input_last_name  = Input(&current_details.lastName, "Введите фамилию", input_opt);
    auto input_first_name = Input(&current_details.firstName, "Введите имя", input_opt);
    auto input_middle_name = Input(&current_details.middleName, "Введите отчество", input_opt);

    // 2. Кнопки действий
    ButtonOption btn_opt;
    btn_opt.transform = [](const EntryState& s) {
        auto element = text(s.label);
        if (s.focused) {
            element = element | inverted | bold;
        }
        return element;
    };

    auto btn_save = Button(" [ Сохранить ] ", [&] {
        // Распаковка полей (фича C++17)
        status_message.clear();
        auto [ok, error, value] = update_employee(current_details);
        if (!ok) {
            // Карточка остаётся открытой, new_record НЕ трогаем, чтобы повторное сохранение сработало как INSERT
            status_message = error;
            return;
        }

        if (new_record) {
            current_details.id = value;
            current_details.hasPhoto = false;
            employees.push_back(current_details);

            search_query.clear();
            last_search_query.clear();
            rebuild_table();

            selected = static_cast<int>(filtered_indices.size()) - 1;
            rows_container->TakeFocus();
            new_record = false; // Запись уже в БД и в списке — теперь это обычная существующая запись
        } else {
            size_t real_idx = filtered_indices[selected];
            employees[real_idx].lastName = current_details.lastName;
            employees[real_idx].firstName = current_details.firstName;
            employees[real_idx].middleName = current_details.middleName;
        }

        // Если меняли фото — сохраняем его отдельно
        if (photo_changed) {
            auto [photo_ok, photo_err, _] = update_employee_photo(current_details.id, current_details.photo);
            if (photo_ok) {
                size_t real_idx = filtered_indices[selected];
                employees[real_idx].hasPhoto = current_details.hasPhoto;
                photo_changed = false;
            } else {
                // Оставляем карточку открытой, чтобы пользователь увидел ошибку загрузки фото
                status_message = photo_err;
                return;
            }
        }

        current_details.photo.clear();
        show_card = false;
    },btn_opt);

    auto btn_cancel = Button(" [ Отмена ] ", [&] {
        show_card = false;
        current_details.photo.clear();
        new_record = false;
    },btn_opt);

    auto btn_change_photo = Button(" [ Изменить фото ] ", [&] { show_file_picker = true; }, btn_opt);

    // Объединяем все интерактивные элементы карточки для навигации стрелками/Tab
    auto card_form_container = Container::Vertical({
        input_last_name,
        input_first_name,
        input_middle_name,
        btn_save,
        btn_cancel,
        btn_change_photo,
    });

    // 3. Отрисовка самой карточки
    auto card_component = Renderer(card_form_container, [&] {
        auto info_block = vbox({
                                hbox({text(" ID:           ") | dim, text(std::to_string(current_details.id)) | bold}),
                                hbox({text(" Таб. номер:   ") | dim, text(optToString(current_details.sn))}),
                                hbox({text(" Внутр. код:   ") | dim, text(std::to_string(current_details.si))}),
                                separator(),
                                hbox({text(" Фамилия:      ") | dim, input_last_name->Render() | flex}),
                                hbox({text(" Имя:          ") | dim, input_first_name->Render() | flex}),
                                hbox({text(" Отчество:     ") | dim, input_middle_name->Render() | flex}),
                                separator(),
                                hbox({text(" Наличие фото: ") | dim, text(current_details.hasPhoto ? "Есть в базе" : "Отсутствует")}),
                                filler(),
                                status_message.empty() ? text("") : text(status_message) | color(Color::Red),
                                hbox({btn_save->Render(), text("  "), btn_cancel->Render(), text("  "), btn_change_photo->Render()}) | center,
                                }) | flex;

        return vbox({
                   text(" Карточка сотрудника (редактирование) ") | bold | center,
                   separator(),
                   hbox({
                       current_photo_element ? current_photo_element : text(""),
                       separator(),
                       info_block,
                   }),
                   separator(),
                   text(current_details.hasPhoto
                            ? " Переход: Tab/Стрелки | Полное фото: F2 | Закрыть: Esc "
                            : " Переход: Tab/Стрелки | Закрыть: Esc ") | dim | center,
               }) |
               borderDouble |
               size(WIDTH, GREATER_THAN, 98) |
               clear_under |
               center;
    });

    // 2. Перехват клавиш в открытой карточке
    auto card_modal = CatchEvent(card_component, [&](Event event) {
        // Открытие фото в полном разрешении по клавише 'f' (или русской 'а')
        if (event == Event::F2) {
            if (current_details.hasPhoto && !current_details.photo.empty()) {
#ifdef _WIN32
                view_employee_photo_from_memory(current_details);
#else
                bool is_graphical_env = (std::getenv("DISPLAY") != nullptr || std::getenv("WAYLAND_DISPLAY") != nullptr);
                if (is_graphical_env) {
                    view_employee_photo_from_memory(current_details);
                } else {
                    // FTXUI временно приостанавливает отрисовку и возвращает обычный режим терминала
                    screen.WithRestoredIO([&] {
                        // view_employee_photo_fullscreen(current_details);
                        view_employee_photo_from_memory(current_details);
                    })(); // <-- Эти скобки запускают обёрнутую функцию!
                }
#endif
            }
            return true;
        }

        if (event == Event::Escape) {
            show_card = false;
            current_details.photo.clear();
            new_record = false;
            return true;
        }

        // Стрелки Вверх/Вниз и обратная табуляция (включая код \033[Z в Linux-терминалах)
        if (event == Event::ArrowDown || event == Event::Tab) {
            card_form_container->OnEvent(Event::Tab);
            return true;
        }
        if (event == Event::ArrowUp || event == Event::TabReverse || event == Event::Special("\033[Z")) {
            card_form_container->OnEvent(Event::TabReverse);
            return true;
        }

        if (event == Event::ArrowRight && btn_save->Focused()) {
            btn_cancel->TakeFocus();
            return true;
        }
        if (event == Event::ArrowLeft && btn_cancel->Focused()) {
            btn_save->TakeFocus();
            return true;
        }

        if (event == Event::ArrowRight && btn_cancel->Focused()) {
            btn_change_photo->TakeFocus();
            return true;
        }
        if (event == Event::ArrowLeft && btn_change_photo->Focused()) {
            btn_cancel->TakeFocus();
            return true;
        }

        // Все остальные клавиши передаём напрямую в контейнер формы
        card_form_container->OnEvent(event);
        return true; // Всегда поглощаем любые события, пока открыта карточка!
    });

    // Окно выбора фото
    auto file_picker_modal = CreateImageFilePicker(
        [&](const std::filesystem::path& chosen_path) {
            std::ifstream f(chosen_path, std::ios::binary | std::ios::ate);
            if (f.is_open()) {
                auto sz = f.tellg();
                f.seekg(0, std::ios::beg);
                current_details.photo.resize(static_cast<size_t>(sz));
                f.read(reinterpret_cast<char*>(current_details.photo.data()), sz);
                current_details.hasPhoto = !current_details.photo.empty();
                current_photo_element = render_employee_photo(current_details.photo);
                photo_changed = true;
            }
            show_file_picker = false;
        },
        [&] { show_file_picker = false; }
    );

    // 3. Обработка нажатия Enter в таблице: запрашиваем БД и строим картинку один раз
    auto table_with_events = CatchEvent(layout, [&](Event event) {
        const auto AltReturn = Event::Special({27, 10}); // или Event::Special("\x1B\n")

        // Если фокус сейчас в строке поиска:
        if (search_input->Focused()) {
            if (event == Event::Escape) {
                if (!search_query.empty()) {
                    search_query.clear();
                    rebuild_table();
                } else {
                    rows_container->TakeFocus(); // Если строка пуста, Esc переводит фокус в таблицу
                }
                return true;
            }
            // Нажатие Enter или стрелки Вниз переводит фокус из поиска на первую найденную строку
            if ((event == Event::Return || event == Event::ArrowDown) && !filtered_indices.empty()) {
                rows_container->TakeFocus();
                return true;
            }
            // Все остальные клавиши (включая 'q' и 'й') печатаются в строку поиска!
            return false;
        }

        // Если фокус в таблице:
        if (event == Event::Character('/') || event == Event::F3) {
            search_input->TakeFocus(); // Быстрый переход в строку поиска по '/' или F3
            return true;
        }

        if (event == Event::Return &&  !filtered_indices.empty()) {
            size_t real_idx = filtered_indices[selected];
            // Загружаем полную запись с BLOB-фото из Firebird
            auto [ok, error, value] = get_employee_details_new(employees[real_idx].id);
            if(ok)
            {
                current_details = std::move(value); //get_employee_details_new(employees[real_idx].id);
                // Превращаем байты JPEG в холст FTXUI
                current_photo_element = render_employee_photo(current_details.photo);

                edit_last_name = current_details.lastName;
                edit_first_name = current_details.firstName;
                edit_middle_name = current_details.middleName;
                status_message.clear();
                input_last_name->TakeFocus();

                photo_changed = false;
                show_card = true;
            } else {
                current_details = std::move(value);
                current_photo_element = render_employee_photo({}); // Или text("Нет фото") | center
                status_message=error;
                show_card = true;
            }
            return true;
        }
        if (event == AltReturn) {
            current_details = {};
            current_photo_element = render_employee_photo({}); // Или text("Нет фото") | center
            status_message.clear();
            input_last_name->TakeFocus();
            photo_changed = false;
            new_record = true;
            show_card = true;
            return true;
        }

        if (event == Event::Delete && !filtered_indices.empty()) {
            // Ссылка на переменные title и msg передалась в конструкторе MessageBox в вёрстку окна
            size_t real_idx = filtered_indices[selected];
            msg_box.show("Удаление",
                         "Удалить " + employees[real_idx].lastName + " " + employees[real_idx].firstName + " " + employees[real_idx].middleName + "?",
                         MessageBoxButtons::YesNo,
                         MessageType::Error);
            show_msg =true;
            return true;
        }

        if (event == Event::Character('q') || event == Event::Escape) {
            screen.Exit();
            return true;
        }
        return false;
    });

    // 8. Объединяем таблицу и карточку в единый интерфейс через dbox

#ifdef _WIN32
    FastWinConsoleBuf fast_buf(std::cout.rdbuf());
    std::cout.rdbuf(&fast_buf);
#endif

    auto root_component = Renderer(table_with_events, [&] {
#ifdef _WIN32
        // Проверяем строго те 4 поля Input, где реально нужен курсор:
        if (show_file_picker) {
            fast_buf.allow_cursor = false; // или true, если в file_picker есть Input в фокусе
        } else if (show_card) {
            fast_buf.allow_cursor = input_last_name->Focused() ||
                                    input_first_name->Focused() ||
                                    input_middle_name->Focused();
        } else if (show_msg) {
            fast_buf.allow_cursor = false;
        }
        else {
            fast_buf.allow_cursor = search_input->Focused();
        }
#endif

        Element document = table_with_events->Render();
        if (show_card) {
            // Накладываем карточку поверх таблицы
            document = dbox({
                document,
                card_modal->Render(),
            });
        }
        if (show_file_picker) {
            document = dbox({document, file_picker_modal->Render()});
        }

        return document;
    });

    root_component |= ftxui::Modal(msg_box.get_component(), &show_msg);

    // auto root_component = table_with_events;
    // root_component |= ftxui::Modal(card_modal, &show_card);
    // root_component |= ftxui::Modal(file_picker_modal, &show_file_picker);

    // Маршрутизируем события в карточку, если она открыта, иначе — в таблицу
    auto app = CatchEvent(root_component, [&](Event event) {
        if (show_msg) return root_component->OnEvent(event); // <-- Передаём события в Modal
        if (show_file_picker) return file_picker_modal->OnEvent(event);
        if (show_card) {
            return card_modal->OnEvent(event);
        }
        return table_with_events->OnEvent(event);
    });

    screen.Loop(app);

#ifdef _WIN32
    std::cout.rdbuf(fast_buf.orig_buf); // возвращаем при выходе
    std::cout << "\033[?25h" << std::flush; // Возвращаем видимость курсора для cmd.exe
#endif

    DBManager::disconnect();
    return 0;

}
