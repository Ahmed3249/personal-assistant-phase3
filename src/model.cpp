#include "model.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <utility>

namespace pa {
namespace {
bool digits(std::string_view value) {
    return !value.empty() && std::all_of(value.begin(), value.end(),
        [](char character) { return character >= '0' && character <= '9'; });
}

int number(std::string_view value) {
    int result = 0;
    for (char digit : value) result = result * 10 + (digit - '0');
    return result;
}

void require(bool condition, const char* message) {
    if (!condition) throw ValidationError(message);
}

bool matchingCategory(const std::string& category, const std::string& filter) {
    return filter.empty() || key(category) == key(filter);
}

template<class Item>
std::vector<Item> dashboardItems(const std::vector<Item>& items, Id owner, const DateRange& range,
                                 std::string_view now) {
    std::vector<Item> result;
    for (const auto& item : items) {
        const PersonalItem& entry = item;
        if (entry.owner() == owner && entry.visibleOnDashboard(now) &&
            range.contains(entry.dashboardDate())) {
            result.push_back(item);
        }
    }
    std::stable_sort(result.begin(), result.end(), [](const Item& first, const Item& second) {
        return first.dashboardDate() < second.dashboardDate();
    });
    return result;
}
}

bool validDate(std::string_view value) {
    if (value.size() != 10 || value[4] != '-' || value[7] != '-' ||
        !digits(value.substr(0, 4)) || !digits(value.substr(5, 2)) || !digits(value.substr(8, 2))) {
        return false;
    }
    const int year = number(value.substr(0, 4));
    const int month = number(value.substr(5, 2));
    const int day = number(value.substr(8, 2));
    if (year == 0 || month < 1 || month > 12 || day < 1) return false;
    const int monthDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return day <= monthDays[month - 1] + static_cast<int>(leap);
}

bool validTime(std::string_view value) {
    return value.size() == 5 && value[2] == ':' && digits(value.substr(0, 2)) &&
        digits(value.substr(3, 2)) && number(value.substr(0, 2)) < 24 && number(value.substr(3, 2)) < 60;
}

bool validDateTime(std::string_view value) {
    return value.size() == 16 && value[10] == ' ' && validDate(value.substr(0, 10)) &&
        validTime(value.substr(11));
}

std::string localNow() {
    const auto current = std::time(nullptr);
    std::tm local{};
    if (localtime_s(&local, &current) != 0) throw std::runtime_error("Local clock unavailable.");
    std::ostringstream result;
    result << std::put_time(&local, "%Y-%m-%d %H:%M");
    return result.str();
}

std::string key(std::string value) {
    for (char& character : value) {
        if (character >= 'A' && character <= 'Z') character += 'a' - 'A';
    }
    return value;
}

Money parseMoney(std::string_view value) {
    const auto point = value.find('.');
    const auto whole = value.substr(0, point);
    const auto fraction = point == value.npos ? std::string_view{} : value.substr(point + 1);
    require(digits(whole) && whole.size() <= 9 &&
        (point == value.npos || (digits(fraction) && fraction.size() <= 2)),
        "Use a positive amount with up to two decimal places (example 250.50).");
    const Money amount = static_cast<Money>(number(whole)) * 100 +
        (fraction.empty() ? 0 : number(fraction) * (fraction.size() == 1 ? 10 : 1));
    require(amount > 0, "Amount must be greater than zero.");
    return amount;
}

std::string formatMoney(Money cents) {
    std::ostringstream output;
    if (cents < 0) output << '-';
    const auto whole = cents < 0 ? -(cents / 100) : cents / 100;
    const auto fraction = cents < 0 ? -(cents % 100) : cents % 100;
    output << whole << '.' << std::setw(2) << std::setfill('0') << fraction;
    return output.str();
}

void validateText(std::string_view value, std::string_view label, bool required) {
    const bool invalid = value.size() > 240 ||
        std::any_of(value.begin(), value.end(), [](unsigned char c) { return c < 32 || c == 127; }) ||
        (required && value.find_first_not_of(' ') == value.npos) ||
        (!value.empty() && (value.front() == ' ' || value.back() == ' '));
    if (invalid) {
        throw ValidationError(std::string(label) +
            " must have valid text (up to 240 bytes, with no leading or trailing spaces).");
    }
}

void DateRange::validate() const {
    require((from.empty() && to.empty()) || (validDate(from) && validDate(to) && from <= to),
        "Enter both dates as YYYY-MM-DD, with start on or before end, or leave both blank.");
}

bool DateRange::contains(std::string_view date) const {
    return from.empty() || (from <= date && date <= to);
}

bool DateRange::intersects(const DateRange& other) const {
    return from.empty() || other.from.empty() || (from <= other.to && other.from <= to);
}

void Profile::validate() const {
    validateText(username, "Username");
    validateText(email, "Email");
    validateText(fullName, "Full name");
    validateText(contact, "Contact", false);
    require(username.size() <= 40 && username.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") == username.npos,
        "Username must use letters, digits, dots, underscores or hyphens (1-40 characters).");
    const auto at = email.find('@');
    const auto dot = email.rfind('.');
    require(at != email.npos && at > 0 && email.find('@', at + 1) == email.npos &&
        dot != email.npos && dot > at + 1 && dot + 1 < email.size() && email.find(' ') == email.npos,
        "Enter a valid email address.");
}

User::User(Id id, Profile profile, std::string credential)
    : id_(id), profile_(std::move(profile)), credential_(std::move(credential)) {
    profile_.validate();
}

PersonalItem::PersonalItem(Id id, Id owner, std::string title)
    : id_(id), owner_(owner), title_(std::move(title)) {
    validateText(title_, "Title");
}

Appointment::Appointment(Id id, Id owner, AppointmentDetails details)
    : PersonalItem(id, owner, details.title), details_(std::move(details)) {
    validateText(details_.description, "Description", false);
    require(validDate(details_.date) && validTime(details_.start) &&
        validTime(details_.end) && details_.start < details_.end,
        "Use a valid date and times, with end after start.");
}

bool Appointment::overlaps(const Appointment& other) const {
    const auto& candidate = other.details();
    return owner() == other.owner() && id() != other.id() && details_.date == candidate.date &&
        details_.start < candidate.end && candidate.start < details_.end;
}

std::string_view Appointment::dashboardDate() const { return details_.date; }
bool Appointment::visibleOnDashboard(std::string_view now) const {
    return details_.date + " " + details_.start >= now;
}

Task::Task(Id id, Id owner, TaskDetails details)
    : PersonalItem(id, owner, details.title), details_(std::move(details)) {
    require(validDate(details_.dueDate), "Enter a valid task due date (YYYY-MM-DD).");
    require(details_.priority == "Low" || details_.priority == "Medium" || details_.priority == "High",
        "Priority must be Low, Medium or High.");
    require(details_.status == "To Do" || details_.status == "In Progress" ||
        details_.status == "Completed" || details_.status == "Cancelled", "Select a valid task status.");
}

std::string_view Task::dashboardDate() const { return details_.dueDate; }
bool Task::visibleOnDashboard(std::string_view) const {
    return details_.status == "To Do" || details_.status == "In Progress";
}

Goal::Goal(Id id, Id owner, GoalDetails details)
    : PersonalItem(id, owner, details.title), details_(std::move(details)) {
    validateText(details_.description, "Description", false);
    require(validDate(details_.targetDate), "Enter a valid goal target date (YYYY-MM-DD).");
    require(details_.progress >= 0 && details_.progress <= 100, "Progress must be between 0 and 100.");
}

std::string_view Goal::dashboardDate() const { return details_.targetDate; }
bool Goal::visibleOnDashboard(std::string_view) const { return details_.progress < 100; }

Event::Event(Id id, Id owner, EventDetails details)
    : PersonalItem(id, owner, details.title), details_(std::move(details)) {
    validateText(details_.description, "Description", false);
    require(validDateTime(details_.dateTime), "Enter event date and time as YYYY-MM-DD HH:MM.");
    require(details_.reminder.empty() ||
        (validDateTime(details_.reminder) && details_.reminder <= details_.dateTime),
        "Reminder must be a valid date and time at or before the event.");
}

std::string_view Event::dashboardDate() const { return std::string_view(details_.dateTime).substr(0, 10); }
bool Event::visibleOnDashboard(std::string_view now) const { return details_.dateTime >= now; }
bool Event::reminderDue(std::string_view now) const {
    return !details_.reminder.empty() && details_.reminder <= now && now <= details_.dateTime;
}

Expense::Expense(Id id, Id owner, ExpenseDetails details)
    : id_(id), owner_(owner), details_(std::move(details)) {
    require(details_.amount > 0 && details_.amount <= maxAmount, "Expense amount is out of range.");
    require(validDate(details_.date), "Enter a valid expense date (YYYY-MM-DD).");
    validateText(details_.category, "Category");
    validateText(details_.description, "Description", false);
}

Budget::Budget(Id id, Id owner, BudgetDetails details)
    : id_(id), owner_(owner), details_(std::move(details)) {
    validateText(details_.title, "Budget name");
    validateText(details_.category, "Category", false);
    details_.period.validate();
    require(!details_.category.empty() || !details_.period.from.empty(),
        "Provide a budget period, a category, or both.");
    require(details_.amount > 0 && details_.amount <= maxAmount, "Budget amount is out of range.");
    require(!details_.threshold || (*details_.threshold > 0 && *details_.threshold <= details_.amount),
        "Alert threshold must be positive and at most the budget amount.");
}

BudgetStatus Budget::summarize(const std::vector<Expense>& expenses, const Filter& filter) const {
    Money total = 0;
    for (const auto& expense : expenses) {
        const auto& entry = expense.details();
        if (expense.owner() == owner_ && details_.period.contains(entry.date) &&
            filter.dates.contains(entry.date) && matchingCategory(entry.category, details_.category) &&
            matchingCategory(entry.category, filter.category)) {
            total += entry.amount;
        }
    }
    return {id_, details_.title, total, details_.amount - total,
        details_.threshold && total >= *details_.threshold, total > details_.amount};
}

Summary Dashboard::generate(const State& state, Id owner, const Filter& filter, std::string_view now) const {
    filter.dates.validate();
    validateText(filter.category, "Category", false);
    require(validDateTime(now), "The current date and time is invalid.");
    Summary result;
    result.appointments = dashboardItems(state.appointments, owner, filter.dates, now);
    std::sort(result.appointments.begin(), result.appointments.end(), [](const auto& a, const auto& b) {
        return a.details().date + a.details().start < b.details().date + b.details().start;
    });
    result.tasks = dashboardItems(state.tasks, owner, filter.dates, now);
    result.goals = dashboardItems(state.goals, owner, filter.dates, now);
    result.events = dashboardItems(state.events, owner, filter.dates, now);
    std::sort(result.events.begin(), result.events.end(), [](const auto& a, const auto& b) {
        return a.details().dateTime < b.details().dateTime;
    });
    for (const auto& expense : state.expenses) {
        if (expense.owner() == owner && filter.dates.contains(expense.details().date) &&
            matchingCategory(expense.details().category, filter.category)) {
            result.expenseTotal += expense.details().amount;
        }
    }
    const std::string today(now.substr(0, 10));
    const auto budgetPeriod = filter.dates.from.empty() ? DateRange{today, today} : filter.dates;
    for (const auto& budget : state.budgets) {
        const auto& details = budget.details();
        if (budget.owner() == owner && details.period.intersects(budgetPeriod) &&
            (details.category.empty() || matchingCategory(details.category, filter.category))) {
            result.budgets.push_back(budget.summarize(state.expenses, filter));
        }
    }
    return result;
}
}
