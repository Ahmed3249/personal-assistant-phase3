#pragma once

#include "model.hpp"

#include <set>
#include <utility>

namespace pa {
class Repository {
public:
    virtual ~Repository() = default;
    virtual State load() = 0;
    virtual void save(const State& state) = 0;
};

class PasswordHasher {
public:
    virtual ~PasswordHasher() = default;
    virtual std::string hash(std::string_view password) const = 0;
    virtual bool verify(std::string_view password, std::string_view credential) const = 0;
};

class OverlapWarning : public ValidationError {
public:
    explicit OverlapWarning(std::string message) : ValidationError(std::move(message)) {}
};

enum class RecordType { Appointment, Task, Goal, Event, Budget, Expense };

class AssistantController {
public:
    AssistantController(Repository& repository, const PasswordHasher& passwords);
    void registerAccount(const Profile& profile, std::string_view password);
    void logIn(std::string_view identity, std::string_view password);
    void logOut();
    bool signedIn() const { return session_.has_value(); }
    Profile profile() const;
    void updateProfile(const Profile& profile);
    void changePassword(std::string_view current, std::string_view replacement);

    std::vector<Appointment> appointments() const;
    std::vector<Task> tasks() const;
    std::vector<Goal> goals() const;
    std::vector<Event> events() const;
    std::vector<Budget> budgets() const;
    std::vector<Expense> expenses() const;

    Id saveAppointment(Id id, AppointmentDetails details, bool allowOverlap = false);
    Id saveTask(Id id, TaskDetails details);
    Id saveGoal(Id id, GoalDetails details);
    Id saveEvent(Id id, EventDetails details);
    Id saveBudget(Id id, BudgetDetails details);
    Id saveExpense(Id id, ExpenseDetails details);
    void remove(RecordType type, Id id);

    Summary dashboard(const Filter& filter, std::string_view now) const;
    std::vector<BudgetStatus> budgetStatuses(const Filter& filter = {}) const;
    std::vector<Event> dueReminders(std::string_view now);

private:
    Id owner() const;
    const User& activeUser() const;
    void checkUniqueness(const Profile& profile, Id except) const;
    void commit(State next);
    Id newId() const;

    template<class Record>
    std::vector<Record> owned(const std::vector<Record>& records) const;
    template<class Record>
    Id replace(Record record, Id editId, std::vector<Record> State::*member);

    Repository& repository_;
    const PasswordHasher& passwords_;
    State state_;
    std::optional<Id> session_;
    std::set<std::pair<Id, std::string>> shownReminders_;
};
}
