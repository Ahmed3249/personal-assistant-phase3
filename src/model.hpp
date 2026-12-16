#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace pa {
using Id = int;
using Money = std::int64_t; // Integer cents.
constexpr Money maxAmount = 99999999999LL;

struct ValidationError : std::runtime_error { using std::runtime_error::runtime_error; };
struct StorageError : std::runtime_error { using std::runtime_error::runtime_error; };

bool validDate(std::string_view value);
bool validTime(std::string_view value);
bool validDateTime(std::string_view value);
std::string localNow();
std::string key(std::string value);
Money parseMoney(std::string_view value);
std::string formatMoney(Money cents);
void validateText(std::string_view value, std::string_view label, bool required = true);

struct DateRange {
    std::string from;
    std::string to;

    void validate() const;
    bool contains(std::string_view date) const;
    bool intersects(const DateRange& other) const;
};

struct Filter {
    DateRange dates;
    std::string category;
};

struct Profile {
    std::string username, email, fullName, contact;
    void validate() const;
};

class User {
public:
    User(Id id, Profile profile, std::string credential);
    Id id() const { return id_; }
    const Profile& profile() const { return profile_; }
    const std::string& credential() const { return credential_; }

private:
    Id id_;
    Profile profile_;
    std::string credential_;
};

class PersonalItem {
public:
    virtual ~PersonalItem() = default;
    Id id() const { return id_; }
    Id owner() const { return owner_; }
    const std::string& title() const { return title_; }

    virtual std::string_view dashboardDate() const = 0;
    virtual bool visibleOnDashboard(std::string_view now) const = 0;

protected:
    PersonalItem(Id id, Id owner, std::string title);

private:
    Id id_, owner_;
    std::string title_;
};

struct AppointmentDetails {
    std::string title, date, start, end, description;
};

class Appointment final : public PersonalItem {
public:
    Appointment(Id id, Id owner, AppointmentDetails details);
    const AppointmentDetails& details() const { return details_; }
    bool overlaps(const Appointment& other) const;
    std::string_view dashboardDate() const override;
    bool visibleOnDashboard(std::string_view now) const override;

private:
    AppointmentDetails details_;
};

struct TaskDetails {
    std::string title, dueDate, priority, status;
};

class Task final : public PersonalItem {
public:
    Task(Id id, Id owner, TaskDetails details);
    const TaskDetails& details() const { return details_; }
    std::string_view dashboardDate() const override;
    bool visibleOnDashboard(std::string_view now) const override;

private:
    TaskDetails details_;
};

struct GoalDetails {
    std::string title, description, targetDate;
    int progress;
};

class Goal final : public PersonalItem {
public:
    Goal(Id id, Id owner, GoalDetails details);
    const GoalDetails& details() const { return details_; }
    std::string_view dashboardDate() const override;
    bool visibleOnDashboard(std::string_view now) const override;

private:
    GoalDetails details_;
};

struct EventDetails {
    std::string title, dateTime, reminder, description;
};

class Event final : public PersonalItem {
public:
    Event(Id id, Id owner, EventDetails details);
    const EventDetails& details() const { return details_; }
    std::string_view dashboardDate() const override;
    bool visibleOnDashboard(std::string_view now) const override;
    bool reminderDue(std::string_view now) const;

private:
    EventDetails details_;
};

struct ExpenseDetails {
    Money amount;
    std::string date, category, description;
};

class Expense {
public:
    Expense(Id id, Id owner, ExpenseDetails details);
    Id id() const { return id_; }
    Id owner() const { return owner_; }
    const ExpenseDetails& details() const { return details_; }

private:
    Id id_, owner_;
    ExpenseDetails details_;
};

struct BudgetDetails {
    std::string title;
    Money amount;
    DateRange period;
    std::string category;
    std::optional<Money> threshold;
};

struct BudgetStatus {
    Id id;
    std::string title;
    Money total, remaining;
    bool thresholdReached, overspent;
};

class Budget {
public:
    Budget(Id id, Id owner, BudgetDetails details);
    Id id() const { return id_; }
    Id owner() const { return owner_; }
    const BudgetDetails& details() const { return details_; }
    BudgetStatus summarize(const std::vector<Expense>& expenses, const Filter& filter = {}) const;

private:
    Id id_, owner_;
    BudgetDetails details_;
};

struct State {
    Id nextId = 1;
    std::vector<User> users;
    std::vector<Appointment> appointments;
    std::vector<Task> tasks;
    std::vector<Goal> goals;
    std::vector<Event> events;
    std::vector<Budget> budgets;
    std::vector<Expense> expenses;
};

struct Summary {
    std::vector<Appointment> appointments;
    std::vector<Task> tasks;
    std::vector<Goal> goals;
    std::vector<Event> events;
    std::vector<BudgetStatus> budgets;
    Money expenseTotal = 0;
};

class Dashboard {
public:
    Summary generate(const State& state, Id owner, const Filter& filter, std::string_view now) const;
};
}
