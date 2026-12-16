#pragma once

#include "controller.hpp"

#include <string>

namespace pa {
class ConsoleView {
public:
    explicit ConsoleView(AssistantController& controller);
    void run();

private:
    std::string ask(const std::string& prompt, bool secret = false);
    bool confirm(const std::string& prompt);
    int integer(const std::string& prompt);
    void showReminders();
    void showDashboard(const Filter& filter = {});
    void showFinance();
    void profileMenu();
    void guestAction();
    void memberAction();

    template<class List, class Print, class Edit, class Extra>
    void records(const std::string& label, RecordType type, List list, Print print, Edit edit,
                 const std::string& extraLabel, Extra extra);

    AssistantController& controller_;
    bool interactive_;
};
}
