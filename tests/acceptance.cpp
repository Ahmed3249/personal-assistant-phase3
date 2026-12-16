#include "windows_storage.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>

using namespace std;

namespace {
using namespace pa;
using namespace chrono;

constexpr auto password = "TestPass123";
constexpr auto today = "2030-12-16";
constexpr auto now = "2030-12-16 09:00";
const DateRange month{"2030-12-01", "2030-12-31"};
const Profile alice{"alice", "alice@example.test", "Alice Example", ""};
const Profile bob{"bob", "bob@example.test", "Bob Example", ""};

void check(bool condition, const char* message) {
    if (!condition) throw runtime_error(message);
}

template<class Error = ValidationError, class Operation>
void rejects(Operation operation) {
    try {
        operation();
    } catch (const Error&) {
        return;
    }
    throw runtime_error("Expected operation to reject invalid input.");
}

class MemoryRepository final : public Repository {
public:
    State state;
    bool failSave = false;
    State load() override { return state; }
    void save(const State& candidate) override {
        if (failSave) throw StorageError("Simulated failed write.");
        state = candidate;
    }
};

class TestPasswords final : public PasswordHasher {
public:
    string hash(string_view secret) const override { return "fixture:" + string(secret); }
    bool verify(string_view secret, string_view saved) const override { return saved == hash(secret); }
};

struct Fixture {
    MemoryRepository repository;
    TestPasswords passwords;
    AssistantController app{repository, passwords};
    explicit Fixture(bool signIn = true) {
        if (signIn) {
            app.registerAccount(alice, password);
            app.logIn("alice", password);
        }
    }
};

class TestDirectory {
public:
    const filesystem::path path = filesystem::current_path() /
        ("test-data-" + to_string(high_resolution_clock::now().time_since_epoch().count()));
    ~TestDirectory() {
        error_code error;
        filesystem::remove_all(path, error);
    }
};

void at01() {
    Fixture f(false);
    f.app.registerAccount(alice, password);
    check(f.repository.state.users.size() == 1, "Registration not persisted.");
    rejects([&] { f.app.registerAccount({"ALICE", bob.email, bob.fullName, ""}, password); });
    rejects([&] { f.app.registerAccount({"other", "ALICE@example.test", bob.fullName, ""}, password); });
    rejects([&] { f.app.registerAccount(bob, "short"); });
    check(f.repository.state.users.size() == 1, "Failed registration changed storage.");
}

void at02() {
    Fixture f(false);
    f.app.registerAccount(alice, password);
    rejects([&] { f.app.logIn("alice", "wrongPass"); });
    check(!f.app.signedIn(), "Invalid login started a session.");
    f.app.logIn("ALICE@example.test", password);
    check(f.app.signedIn() && f.app.profile().username == "alice", "Valid login failed.");
    f.app.logOut();
    rejects([&] { f.app.dashboard({}, now); });
}

void at03() {
    Fixture f;
    auto profile = f.app.profile();
    profile.fullName = "Alice Updated";
    f.app.updateProfile(profile);
    check(f.app.profile().fullName == profile.fullName, "Profile update failed.");
    rejects([&] { f.app.changePassword("incorrect", "NewPass321"); });
    f.app.logOut();
    rejects([&] { f.app.logIn("alice", "NewPass321"); });
    f.app.logIn("alice", password);
    f.app.changePassword(password, "NewPass321");
    f.app.logOut();
    rejects([&] { f.app.logIn("alice", password); });
    f.app.logIn("alice", "NewPass321");
    check(f.app.signedIn(), "New password failed.");
}

void at04() {
    Fixture f;
    const auto id = f.app.saveAppointment(0, {"First", today, "10:00", "11:00", "Notes"});
    f.app.saveAppointment(id, {"Edited", today, "11:00", "12:00", ""});
    check(f.app.appointments().at(0).title() == "Edited", "Edited appointment not listed.");
    f.app.remove(RecordType::Appointment, id);
    check(f.app.appointments().empty() && f.repository.state.appointments.empty(), "Delete failed.");
}

void at05() {
    Fixture f;
    const auto id = f.app.saveAppointment(0, {"First", today, "10:00", "11:00", ""});
    const AppointmentDetails overlap{"Second", today, "10:30", "11:30", ""};
    rejects<OverlapWarning>([&] { f.app.saveAppointment(0, overlap); });
    check(f.repository.state.appointments.size() == 1, "Conflict was saved before confirmation.");
    f.app.saveAppointment(id, {"Same time", today, "10:00", "11:00", ""});
    f.app.saveAppointment(0, {"Adjacent", today, "09:00", "10:00", ""});
    f.app.saveAppointment(0, overlap, true);
    check(f.app.appointments().size() == 3, "Explicit overlap confirmation failed.");
}

void at06() {
    Fixture f;
    auto task = TaskDetails{"Study", today, "High", "To Do"};
    const auto id = f.app.saveTask(0, task);
    task.status = "In Progress";
    f.app.saveTask(id, task);
    check(f.app.tasks().at(0).details().status == "In Progress", "Task status did not update.");
    task.status = "Invalid";
    rejects([&] { f.app.saveTask(id, task); });
    f.app.remove(RecordType::Task, id);
    check(f.app.tasks().empty(), "Task delete failed.");
}

void at07() {
    Fixture f;
    auto goal = GoalDetails{"Learn C++", "", today, 0};
    const auto id = f.app.saveGoal(0, goal);
    goal.progress = 65;
    f.app.saveGoal(id, goal);
    goal.progress = 120;
    rejects([&] { f.app.saveGoal(id, goal); });
    check(f.app.goals().at(0).details().progress == 65, "Invalid progress overwrote 65%.");
    f.app.remove(RecordType::Goal, id);
    check(f.app.goals().empty(), "Goal delete failed.");
}

void at08() {
    Fixture f;
    const auto id = f.app.saveEvent(0, {"Meeting", "2030-12-16 10:00", "2030-12-16 09:30", ""});
    check(f.app.events().at(0).details().reminder == "2030-12-16 09:30", "Reminder not saved.");
    check(f.app.dueReminders(now).empty(), "Reminder appeared too early.");
    check(f.app.dueReminders("2030-12-16 09:30").at(0).id() == id, "Due reminder missing.");
    check(f.app.dueReminders("2030-12-16 09:31").empty(), "Duplicate reminder.");
    rejects([&] { f.app.saveEvent(id, {"Meeting", "2030-12-16 10:00", "2030-12-16 11:00", ""}); });
    f.app.saveEvent(id, {"Updated", "2030-12-16 12:00", "", "Notes"});
    check(f.app.events().at(0).title() == "Updated", "Event update failed.");
    f.app.remove(RecordType::Event, id);
    check(f.app.events().empty(), "Event delete failed.");
}

void at09() {
    Fixture f;
    const auto id = f.app.saveBudget(0, {"Monthly", 500000, month, "", 400000});
    check(f.app.budgets().at(0).details().amount == 500000 &&
        f.app.budgets().at(0).details().threshold == 400000, "Budget or threshold missing.");
    f.app.saveBudget(id, {"Food", 500000, {}, "Food", nullopt});
    check(f.app.budgets().at(0).details().category == "Food", "Category-only budget failed.");
    f.app.remove(RecordType::Budget, id);
    check(f.app.budgets().empty(), "Budget delete failed.");
}

void at10() {
    Fixture f;
    const auto id = f.app.saveExpense(0, {25000, today, "Food", "Lunch"});
    f.app.saveExpense(id, {27550, today, "Food", "Updated"});
    check(f.repository.state.expenses.at(0).details().amount == 27550, "Expense edit was not persisted.");
    f.app.remove(RecordType::Expense, id);
    check(f.app.expenses().empty() && f.repository.state.expenses.empty(), "Expense delete failed.");
}

void at11() {
    Fixture f;
    f.app.saveBudget(0, {"Food", 100000, month, "Food", nullopt});
    f.app.saveExpense(0, {35000, today, "food", ""});
    f.app.saveExpense(0, {5200, today, "Transport", ""});
    f.app.saveExpense(0, {4500, "2031-01-01", "Food", ""});
    const auto budget = f.app.budgetStatuses().at(0);
    check(budget.total == 35000 && budget.remaining == 65000, "Incorrect qualifying total or remaining amount.");
}

void at12() {
    Fixture f;
    f.app.saveBudget(0, {"Monthly", 100000, month, "", 80000});
    f.app.saveExpense(0, {80000, today, "Food", ""});
    auto status = f.app.budgetStatuses().at(0);
    check(status.thresholdReached && !status.overspent, "Threshold equality handled incorrectly.");
    const auto id = f.app.saveExpense(0, {20000, today, "Food", ""});
    check(!f.app.budgetStatuses().at(0).overspent, "Exact limit is overspending.");
    f.app.saveExpense(id, {30000, today, "Food", ""});
    status = f.app.budgetStatuses().at(0);
    check(status.overspent && status.remaining == -10000, "Overspending warning or remaining amount is wrong.");
}

void at13() {
    Fixture f;
    f.app.saveAppointment(0, {"Upcoming", today, "10:00", "11:00", ""});
    f.app.saveAppointment(0, {"Past", today, "05:00", "06:00", ""});
    f.app.saveTask(0, {"Pending", today, "High", "To Do"});
    f.app.saveTask(0, {"Done", today, "High", "Completed"});
    f.app.saveGoal(0, {"Active", "", today, 65});
    f.app.saveGoal(0, {"Finished", "", today, 100});
    f.app.saveEvent(0, {"Event", "2030-12-16 13:00", "", ""});
    f.app.saveBudget(0, {"Current", 100000, month, "", nullopt});
    const auto summary = f.app.dashboard({}, now);
    check(summary.appointments.size() == 1 && summary.tasks.size() == 1 && summary.goals.size() == 1 &&
        summary.events.size() == 1 && summary.budgets.size() == 1, "Dashboard contains missing or extra items.");
}

void at14() {
    Fixture f;
    f.app.saveBudget(0, {"Monthly", 100000, month, "", nullopt});
    f.app.saveBudget(0, {"Transport", 100000, month, "Transport", nullopt});
    f.app.saveTask(0, {"Outside", "2030-12-17", "High", "To Do"});
    f.app.saveGoal(0, {"Within", "", today, 65});
    f.app.saveExpense(0, {20000, today, "Food", ""});
    f.app.saveExpense(0, {35000, today, "Transport", ""});
    f.app.saveExpense(0, {50000, "2030-12-17", "Food", ""});
    const auto selection = f.app.dashboard({{today, today}, "food"}, now);
    check(selection.tasks.empty() && selection.goals.size() == 1 && selection.expenseTotal == 20000 &&
        selection.budgets.size() == 1 && selection.budgets[0].total == 20000, "Filtering did not combine criteria.");
    rejects([&] { f.app.dashboard({{"2030-12-17", today}, ""}, now); });
}

void at15() {
    Fixture f;
    const auto privateId = f.app.saveExpense(0, {25000, today, "Food", ""});
    f.app.logOut();
    rejects([&] { f.app.expenses(); });
    f.app.registerAccount(bob, password);
    f.app.logIn("bob", password);
    check(f.app.expenses().empty() && f.app.dashboard({}, now).expenseTotal == 0, "Private records leaked.");
    rejects([&] { f.app.saveExpense(privateId, {100, today, "Food", ""}); });
    rejects([&] { f.app.remove(RecordType::Expense, privateId); });
    f.app.logOut();
    f.app.logIn("alice", password);
    check(f.app.expenses().at(0).details().amount == 25000, "Another user modified a private record.");
}

void at16() {
    const TestDirectory directory;
    const CngPasswordHasher passwords;
    {
        CsvRepository repository(directory.path);
        AssistantController app(repository, passwords);
        app.registerAccount(alice, password);
        app.logIn("alice", password);
        app.saveAppointment(0, {"Appointment", today, "10:00", "11:00", ""});
        app.saveTask(0, {"Task", today, "High", "To Do"});
        app.saveGoal(0, {"Goal", "", today, 65});
        app.saveEvent(0, {"Event", "2030-12-16 10:00", now, ""});
        app.saveBudget(0, {"Monthly", 100000, month, "", 80000});
        app.saveExpense(0, {25000, today, "Food", "Lunch, \"coffee\""});
        rejects<StorageError>([&] { CsvRepository second(directory.path); });
        check(repository.load().users.at(0).credential().find(password) == string::npos,
            "Stored credential contains the password.");
    }
    {
        CsvRepository repository(directory.path);
        AssistantController app(repository, passwords);
        rejects([&] { app.logIn("alice", "Incorrect123"); });
        app.logIn("alice", password);
        const auto summary = app.dashboard({}, now);
        check(summary.appointments.size() == 1 && summary.tasks.size() == 1 && summary.goals.size() == 1 &&
            summary.events.size() == 1 && summary.budgets.size() == 1 && summary.expenseTotal == 25000 &&
            app.expenses().at(0).details().description == "Lunch, \"coffee\"", "Round-trip lost data.");
        const auto before = app.expenses().size();
        filesystem::create_directory(directory.path / "assistant.csv.tmp");
        rejects<StorageError>([&] { app.saveExpense(0, {500, today, "Food", ""}); });
        check(app.expenses().size() == before && repository.load().expenses.size() == before,
            "Failed CSV write modified memory or disk.");
    }
}

void at17() {
    Fixture f;
    check(!validDate("2030-02-29") && validDate("2032-02-29") && !validTime("24:00"), "Date validation failed.");
    check(parseMoney("250.05") == 25005 && formatMoney(-1) == "-0.01", "Monetary conversion failed.");
    rejects([] { parseMoney("0.00"); });
    rejects([] { parseMoney("1.001"); });
    rejects([&] { f.app.saveAppointment(0, {"Bad", today, "12:00", "11:00", ""}); });
    f.repository.failSave = true;
    rejects<StorageError>([&] { f.app.saveTask(0, {"Unsaved", today, "Low", "To Do"}); });
    check(f.app.tasks().empty() && f.repository.state.tasks.empty(), "Failed save changed state.");
}

void at18() {
    const TestDirectory directory;
    CsvRepository repository(directory.path);
    State populated;
    const CngPasswordHasher cng;
    populated.users.emplace_back(1, alice, cng.hash(password));
    for (Id id = 2; id <= 10001; ++id) {
        populated.tasks.emplace_back(id, 1, TaskDetails{"Performance fixture", today, "Medium", "To Do"});
    }
    populated.nextId = 10002;
    repository.save(populated);
    AssistantController realLogin(repository, cng);
    realLogin.logIn("alice", password);
    auto withinLimit = [](const char* action, const auto& run) {
        const auto start = steady_clock::now();
        run();
        const auto elapsed = duration_cast<milliseconds>(steady_clock::now() - start);
        cout << action << ": " << elapsed.count() << " ms\n";
        check(elapsed < seconds(2), "Operation exceeded the two-second performance target.");
    };
    withinLimit("View", [&] { check(realLogin.dashboard({}, now).tasks.size() == 10000, "Wrong fixture size."); });
    Id id = 0;
    withinLimit("Add", [&] { id = realLogin.saveTask(0, {"New", today, "Low", "To Do"}); });
    withinLimit("Edit", [&] { realLogin.saveTask(id, {"Changed", today, "Low", "Completed"}); });
    withinLimit("Delete", [&] { realLogin.remove(RecordType::Task, id); });
}

void at19() {
    const TestDirectory directory;
    filesystem::create_directory(directory.path);
    const auto path = directory.path / "assistant.csv";
    const string corrupt = "\"personal-assistant-v1\",\"4\"\n\"task\",\"3\",\"99\",\"Private\"\n";
    { ofstream file(path, ios::binary); file << corrupt; }
    CsvRepository repository(directory.path);
    rejects<StorageError>([&] { repository.load(); });
    ifstream file(path, ios::binary);
    const string actual((istreambuf_iterator<char>(file)), istreambuf_iterator<char>());
    check(actual == corrupt, "Invalid CSV was silently overwritten.");
}
}

int main(int argc, char* argv[]) {
    const map<string, void(*)()> tests = {
        {"AT01", at01}, {"AT02", at02}, {"AT03", at03}, {"AT04", at04}, {"AT05", at05},
        {"AT06", at06}, {"AT07", at07}, {"AT08", at08}, {"AT09", at09}, {"AT10", at10},
        {"AT11", at11}, {"AT12", at12}, {"AT13", at13}, {"AT14", at14}, {"AT15", at15},
        {"AT16", at16}, {"AT17", at17}, {"AT18", at18}, {"AT19", at19}
    };
    const auto run = [](const auto& test) {
        const auto& [id, execute] = test;
        try {
            execute();
            cout << id << " passed\n";
            return true;
        } catch (const exception& error) {
            cerr << id << " failed: " << error.what() << '\n';
            return false;
        }
    };
    if (argc > 2) {
        cerr << "Usage: acceptance_tests [AT01-AT19]\n";
        return 2;
    }
    if (argc == 2) {
        const auto selected = tests.find(argv[1]);
        if (selected == tests.end()) {
            cerr << "Unknown test ID: " << argv[1] << ". Use AT01-AT19.\n";
            return 2;
        }
        return run(*selected) ? 0 : 1;
    }

    size_t passed = 0;
    for (const auto& test : tests) {
        if (run(test)) ++passed;
    }
    cout << passed << '/' << tests.size() << " tests passed.\n";
    return passed == tests.size() ? 0 : 1;
}
