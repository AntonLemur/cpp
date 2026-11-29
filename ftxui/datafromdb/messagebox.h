#ifndef MESSAGEBOX_H
#define MESSAGEBOX_H

#include <ftxui/component/component.hpp>
#include <functional>
#include <string>
#undef MessageBox //из-за конфликта имён с системным заголовком Windows (в windows.h есть #define MessageBox MessageBoxW)

enum class MessageType { Info, Warning, Error};
enum class MessageBoxButtons { OK, OKCancel, YesNo, YesNoCancel, RetryCancel, AbortRetryIgnore };

class MessageBox
{
    public:
        MessageBox(std::function<void()> on_ok, std::function<void()> on_cancel, std::string title = "", std::string msg = "",
                   MessageBoxButtons messageboxbuttons = MessageBoxButtons::OK,
                   MessageType messagetype = MessageType::Info);

        ftxui::Component get_component() {
            return m_dlg;
        }
        void show(std::string title, std::string msg,
                  MessageBoxButtons messageboxbuttons = MessageBoxButtons::OK, MessageType messagetype = MessageType::Info);
    private:
        std::string m_title;
        std::string m_msg;
        ftxui::Component m_dlg;
        MessageType m_type;
        MessageBoxButtons m_boxbuttons;
        ftxui::Component m_buttons;
        std::function<void()> m_on_ok;
        std::function<void()> m_on_cancel;

        void rebuild_buttons();
};

#endif // MESSAGEBOX_H
