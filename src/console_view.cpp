#include "console_view.hpp"

#include <windows.h>
#include <io.h>

#include <charconv>
#include <iostream>
#include <string_view>

using namespace std;

namespace pa {
namespace {
struct InputEnded {};

void say(const Appointment& record) {
    const auto& d = record.details();
    cout << '#' << record.id() << "  " << d.title << " | " << d.date << " " << d.start
              << "-" << d.end << " | " << d.description << '\n';
}

void say(const Task& record) {
    const auto& d = record.details();
    cout << '#' << record.id() << "  " << d.title << " | Due " << d.dueDate << " | "
              << d.priority << " | " << d.status << '\n';
}

void say(const Goal& record) {
    const auto& d = record.details();
    cout << '#' << record.id() << "  " << d.title << " | Target " << d.targetDate << " | "
              << d.progress << "% | " << d.description << '\n';
}

void say(const Event& record) {
    const auto& d = record.details();
    cout << '#' << record.id() << "  " << d.title << " | " << d.dateTime << " | Reminder "
              << (d.reminder.empty() ? "off" : d.reminder) << " | " << d.description << '\n';
}

void say(const Budget& record) {
    const auto& d = record.details();
    cout << '#' << record.id() << "  " << d.title << " | Limit " << formatMoney(d.amount)
              << " | " << (d.period.from.empty() ? "Any date" : d.period.from + " to " + d.period.to)
              << " | " << (d.category.empty() ? "Any category" : d.category)
              << " | Threshold " << (d.threshold ? formatMoney(*d.threshold) : "off") << '\n';
}

void say(const Expense& record) {
    const auto& d = record.details();
    cout << '#' << record.id() << "  " << formatMoney(d.amount) << " | " << d.date << " | "
              << d.category << " | " << d.description << '\n';
}

void say(const BudgetStatus& status) {
    cout << '#' << status.id << "  " << status.title << " | Spent " << formatMoney(status.total)
              << " | Remaining " << formatMoney(status.remaining);
    if (status.thresholdReached) cout << " | ALERT: threshold reached";
    if (status.overspent) cout << " | ALERT: budget exceeded";
    cout << '\n';
}

template<class Record>
void showList(const string& name, const vector<Record>& items) {
    cout << "\n" << name << "\n";
    if (items.empty()) cout << "  No matching records.\n";
    for (const auto& record : items) say(record);
}

template<class Record>
const Record& selected(const vector<Record>& records, Id id) {
    for (const auto& record : records) {
        if (record.id() == id) return record;
    }
    throw ValidationError("Record not found.");
}

void echo(wstring_view text) {
    DWORD count = 0;
    WriteConsoleW(GetStdHandle(STD_OUTPUT_HANDLE), text.data(), static_cast<DWORD>(text.size()), &count, nullptr);
}

string utf8(const wstring& value) {
    if (value.empty()) return {};
    const int length = static_cast<int>(value.size());
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                                        length, nullptr, 0, nullptr, nullptr);
    if (size == 0) throw ValidationError("Input contains invalid Unicode.");
    string output(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                        length, output.data(), size, nullptr, nullptr);
    return output;
}
}

ConsoleView::ConsoleView(AssistantController& controller)
    : controller_(controller), interactive_(_isatty(_fileno(stdin)) && _isatty(_fileno(stdout))) {
    if (interactive_) SetConsoleOutputCP(CP_UTF8);
}

void ConsoleView::showReminders() {
    if (!controller_.signedIn()) return;
    for (const auto& event : controller_.dueReminders(localNow())) {
        cout << "\nREMINDER: " << event.title() << " | " << event.details().dateTime << "\n";
    }
}

string ConsoleView::ask(const string& prompt, bool secret) {
    if (!interactive_) {
        showReminders();
        cout << prompt << ": " << flush;
        string input;
        if (!getline(cin, input)) throw InputEnded{};
        if (!input.empty() && input.back() == '\r') input.pop_back();
        return input;
    }

    showReminders();
    cout << prompt << ": " << flush;
    wstring input;
    auto lastCheck = GetTickCount64();
    const auto consoleInput = GetStdHandle(STD_INPUT_HANDLE);
    while (true) {
        if (controller_.signedIn() && GetTickCount64() - lastCheck >= 1000) {
            lastCheck = GetTickCount64();
            const auto reminders = controller_.dueReminders(localNow());
            if (!reminders.empty()) {
                cout << '\n';
                for (const auto& event : reminders) {
                    cout << "REMINDER: " << event.title() << " | " << event.details().dateTime << '\n';
                }
                cout << prompt << ": " << flush;
                if (!secret) echo(input);
            }
        }
        const auto wait = WaitForSingleObject(consoleInput, 40);
        if (wait == WAIT_TIMEOUT) continue;
        INPUT_RECORD event{};
        DWORD count = 0;
        if (wait != WAIT_OBJECT_0 || !ReadConsoleInputW(consoleInput, &event, 1, &count) || count == 0) {
            throw InputEnded{};
        }
        if (event.EventType != KEY_EVENT || !event.Event.KeyEvent.bKeyDown) continue;
        const auto character = event.Event.KeyEvent.uChar.UnicodeChar;
        if (character == L'\r' || character == L'\n') {
            cout << '\n';
            return utf8(input);
        } else if (character == 26) {
            throw InputEnded{};
        } else if (character == L'\b') {
            if (!input.empty()) {
                const auto previous = input.back();
                input.pop_back();
                if (previous >= 0xDC00 && previous <= 0xDFFF && !input.empty() &&
                    input.back() >= 0xD800 && input.back() <= 0xDBFF) input.pop_back();
                if (!secret) echo(L"\b \b");
            }
        } else if (character >= 32 && character != 127 && input.size() < 1024) {
            input.push_back(static_cast<wchar_t>(character));
            if (!secret) echo(wstring(1, static_cast<wchar_t>(character)));
        }
    }
}

bool ConsoleView::confirm(const string& prompt) {
    const auto answer = key(ask(prompt + " (y/N)"));
    return answer == "y" || answer == "yes";
}

int ConsoleView::integer(const string& prompt) {
    const auto value = ask(prompt);
    int result = 0;
    const auto end = value.data() + value.size();
    const auto parsed = from_chars(value.data(), end, result);
    if (parsed.ec != errc{} || parsed.ptr != end) throw ValidationError("Enter a whole number.");
    return result;
}

void ConsoleView::showDashboard(const Filter& filter) {
    const auto summary = controller_.dashboard(filter, localNow());
    cout << "\n=== Dashboard ===\n";
    showList("Upcoming appointments", summary.appointments);
    showList("Upcoming events", summary.events);
    showList("Pending tasks", summary.tasks);
    showList("Active goals", summary.goals);
    showList("Budget status", summary.budgets);
    cout << "Recorded expenses for selection: " << formatMoney(summary.expenseTotal) << '\n';
}

void ConsoleView::showFinance() {
    showList("Budget status and spending alerts", controller_.budgetStatuses());
}

void ConsoleView::profileMenu() {
    const auto profile = controller_.profile();
    cout << "\n=== Profile ===\n" << profile.fullName << " (" << profile.username << ")\n"
              << profile.email << " | " << profile.contact << "\n1 Edit profile  2 Change password  0 Back\n";
    const auto action = ask("Choose");
    if (action == "1") {
        controller_.updateProfile({ask("Username"), ask("Email"), ask("Full name"), ask("Contact (optional)")});
        cout << "Profile updated.\n";
    } else if (action == "2") {
        const auto current = ask("Current password", true);
        const auto replacement = ask("New password (8-128 bytes)", true);
        controller_.changePassword(current, replacement);
        cout << "Password updated.\n";
    } else if (action != "0") {
        throw ValidationError("Select a listed option.");
    }
}

void ConsoleView::guestAction() {
    cout << "\n1 Register  2 Log in  0 Exit\n";
    const auto action = ask("Choose");
    if (action == "1") {
        const Profile profile{ask("Username"), ask("Email"), ask("Full name"), ask("Contact (optional)")};
        controller_.registerAccount(profile, ask("Password (8-128 bytes)", true));
        cout << "Account created. Log in to continue.\n";
    } else if (action == "2") {
        const auto identity = ask("Username or email");
        controller_.logIn(identity, ask("Password", true));
        cout << "Logged in.\n";
        showDashboard();
    } else if (action == "0") {
        throw InputEnded{};
    } else {
        throw ValidationError("Select a listed option.");
    }
}

template<class List, class Print, class Edit, class Extra>
void ConsoleView::records(const string& label, RecordType type, List list, Print print, Edit edit,
                          const string& extraLabel, Extra extra) {
    while (true) {
        try {
            const auto items = list();
            cout << "\n=== " << label << " ===\n";
            if (items.empty()) cout << "No records yet.\n";
            for (const auto& item : items) print(item);
            cout << "1 Add  2 Edit  3 Delete";
            if (!extraLabel.empty()) cout << "  4 " << extraLabel;
            cout << "  0 Back\n";
            const auto action = ask("Choose");
            if (action == "0") return;
            if (action == "1") {
                edit(0);
            } else if (action == "2" || action == "3" || (action == "4" && !extraLabel.empty())) {
                const Id id = integer("Record ID");
                const auto& record = selected(items, id);
                if (action == "2") {
                    cout << "Enter the full replacement details for #" << id << ".\n";
                    edit(id);
                } else if (action == "3") {
                    if (confirm("Delete record #" + to_string(id))) {
                        controller_.remove(type, id);
                        cout << "Record deleted.\n";
                        if (type == RecordType::Expense || type == RecordType::Budget) showFinance();
                    } else {
                        cout << "Delete cancelled.\n";
                    }
                } else {
                    extra(record);
                }
            } else {
                throw ValidationError("Select a listed option.");
            }
        } catch (const runtime_error& error) {
            cout << "Error: " << error.what() << '\n';
        }
    }
}

void ConsoleView::memberAction() {
    const auto print = [](const auto& item) { say(item); };
    const auto noExtra = [](const auto&) {};
    const auto saved = [](Id id) { cout << "Saved record #" << id << ".\n"; };
    cout << "\n1 Dashboard   2 Appointments  3 Tasks     4 Goals   5 Events\n"
                 "6 Budgets     7 Expenses      8 Profile   9 Filter dashboard\n"
                 "10 Spending status   11 Log out   0 Exit\n";
    const auto action = ask("Choose");
    if (action == "0") throw InputEnded{};
    if (action == "1") {
        showDashboard();
    } else if (action == "2") {
        records("Appointments", RecordType::Appointment, [this] { return controller_.appointments(); },
            print, [&](Id id) {
                const AppointmentDetails details{ask("Title"), ask("Date (YYYY-MM-DD)"), ask("Start (HH:MM)"),
                    ask("End (HH:MM)"), ask("Description (optional)")};
                try {
                    saved(controller_.saveAppointment(id, details));
                } catch (const OverlapWarning& warning) {
                    cout << "Warning: " << warning.what() << '\n';
                    if (confirm("Save despite the conflict")) saved(controller_.saveAppointment(id, details, true));
                    else cout << "Save cancelled. Select Add or Edit to revise the details.\n";
                }
            }, "", noExtra);
    } else if (action == "3") {
        const auto status = [this] { return ask("Status (To Do / In Progress / Completed / Cancelled)"); };
        records("Tasks", RecordType::Task, [this] { return controller_.tasks(); }, print, [&](Id id) {
            saved(controller_.saveTask(id, {ask("Title"), ask("Due date (YYYY-MM-DD)"),
                ask("Priority (Low / Medium / High)"), status()}));
        }, "Update status", [&](const Task& task) {
            auto details = task.details();
            details.status = status();
            saved(controller_.saveTask(task.id(), details));
        });
    } else if (action == "4") {
        records("Goals", RecordType::Goal, [this] { return controller_.goals(); }, print, [&](Id id) {
            saved(controller_.saveGoal(id, {ask("Title"), ask("Description (optional)"),
                ask("Target date (YYYY-MM-DD)"), integer("Progress (0-100)")}));
        }, "Update progress", [&](const Goal& goal) {
            auto details = goal.details();
            details.progress = integer("Progress (0-100)");
            saved(controller_.saveGoal(goal.id(), details));
        });
    } else if (action == "5") {
        records("Events", RecordType::Event, [this] { return controller_.events(); }, print, [&](Id id) {
            saved(controller_.saveEvent(id, {ask("Title"), ask("Event date/time (YYYY-MM-DD HH:MM)"),
                ask("Reminder date/time (YYYY-MM-DD HH:MM, optional)"), ask("Description (optional)")}));
        }, "", noExtra);
    } else if (action == "6") {
        records("Budgets", RecordType::Budget, [this] { return controller_.budgets(); }, print, [&](Id id) {
            BudgetDetails details{ask("Budget name"), parseMoney(ask("Amount")),
                {ask("Start date (YYYY-MM-DD, optional)"), ask("End date (YYYY-MM-DD, optional)")},
                ask("Category (optional)"), nullopt};
            const auto threshold = ask("Alert threshold (optional)");
            if (!threshold.empty()) details.threshold = parseMoney(threshold);
            saved(controller_.saveBudget(id, details));
            showFinance();
        }, "", noExtra);
    } else if (action == "7") {
        records("Expenses", RecordType::Expense, [this] { return controller_.expenses(); }, print, [&](Id id) {
            saved(controller_.saveExpense(id, {parseMoney(ask("Amount")), ask("Date (YYYY-MM-DD)"),
                ask("Category"), ask("Description (optional)")}));
            showFinance();
        }, "", noExtra);
    } else if (action == "8") {
        profileMenu();
    } else if (action == "9") {
        const Filter filter{{ask("Start date (YYYY-MM-DD, optional)"), ask("End date (YYYY-MM-DD, optional)")},
            ask("Finance category (optional)")};
        showDashboard(filter);
    } else if (action == "10") {
        showFinance();
    } else if (action == "11") {
        controller_.logOut();
        cout << "Logged out.\n";
    } else {
        throw ValidationError("Select a listed option.");
    }
}

void ConsoleView::run() {
    cout << "PERSONAL ASSISTANT\n";
    try {
        while (true) {
            try {
                if (controller_.signedIn()) memberAction();
                else guestAction();
            } catch (const runtime_error& error) {
                cout << "Error: " << error.what() << '\n';
            }
        }
    } catch (const InputEnded&) {
        controller_.logOut();
        cout << "\nGoodbye.\n";
    }
}
}
