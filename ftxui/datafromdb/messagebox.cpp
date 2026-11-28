#include "messagebox.h"
#include <sstream>

MessageBox::MessageBox(std::function<void()> on_ok, std::function<void()> on_cancel, std::string title, std::string msg,
                       MessageBoxButtons messageboxbuttons,
                       MessageType messagetype)
    : m_title(std::move(title)), m_msg(std::move(msg)), m_boxbuttons(messageboxbuttons), m_type(messagetype),
        m_on_ok(std::move(on_ok)), m_on_cancel(std::move(on_cancel)) {
    using namespace ftxui;
    m_buttons = Container::Horizontal({});

    auto component = Renderer(m_buttons,[this]() {
        Color background = Color::Blue;
        Color foreground = Color::White;

        if (m_type == MessageType::Error) {
            background = Color::Red;
            foreground = Color::Yellow;
        } else if (m_type == MessageType::Warning) {
            background = Color::Yellow;
            foreground = Color::Black;
        }

        Elements lines;
        std::stringstream ss(m_msg);
        std::string line;
        while (std::getline(ss, line, '\n')) {
            lines.push_back(text(line) | hcenter);
        }

        return window(text(m_title) | hcenter,
                   vbox({
                         vbox(std::move(lines)),
                         separator(),
                         m_buttons->Render() | center
                        }
                   )
            ) | bgcolor(background)
            | color(foreground)
            | bold
            | size(WIDTH, GREATER_THAN, 30)  //
            // | border
            | clear_under
            | center;
    });

    auto root_component = CatchEvent(component, [this](Event event) {
        if (event == Event::Escape) {
            if (m_on_cancel) m_on_cancel();
            return true;
        }
        return false;
    });

    m_dlg = std::move(root_component);
}

void MessageBox::rebuild_buttons() {
    using namespace ftxui;

    m_buttons->DetachAllChildren();

    ButtonOption button_style;
    button_style.transform = [](const EntryState& s) {
        auto element = text(s.label);
        if (s.focused) {
            element = element | inverted | bold;
        }
        return element;
    };

    if (m_boxbuttons == MessageBoxButtons::OK) {
        m_buttons->Add(Button(" [ ОК ] ", m_on_ok, button_style));
    } else if (m_boxbuttons == MessageBoxButtons::OKCancel) {
        m_buttons->Add(Button(" [ ОК ] ", m_on_ok, button_style));
        m_buttons->Add(Button(" [ Отмена ] ", m_on_cancel, button_style));
    } else if (m_boxbuttons == MessageBoxButtons::YesNo) {
        auto btn_yes = Button(" [ Да ] ", m_on_ok, button_style);
        auto btn_no = Button(" [ Нет ] ", m_on_cancel, button_style);
        m_buttons->Add(btn_yes);
        m_buttons->Add(btn_no);
        btn_no->TakeFocus(); // Фокус по умолчанию на "Нет" (как в mc)
    } else if (m_boxbuttons == MessageBoxButtons::RetryCancel) {
        m_buttons->Add(Button(" [ Повторить ] ", m_on_ok, button_style));
        m_buttons->Add(Button(" [ Прервать ] ", m_on_cancel, button_style)); // Исправлен колбэк
    }
}

void MessageBox::show(std::string title, std::string msg,
                      MessageBoxButtons messageboxbuttons, MessageType messagetype) {
    m_title = std::move(title);
    m_msg = std::move(msg);
    m_boxbuttons = messageboxbuttons;
    m_type = messagetype;

    rebuild_buttons();
}
