#include "controller.hpp"

#include <algorithm>
#include <limits>

namespace pa {
namespace {
void validatePassword(std::string_view password) {
    if (password.size() < 8 || password.size() > 128 ||
        password.find_first_not_of(' ') == password.npos ||
        std::any_of(password.begin(), password.end(), [](unsigned char c) { return c < 32 || c == 127; })) {
        throw ValidationError("Password must contain 8-128 bytes of text.");
    }
}

template<class Records>
auto findOwned(Records& records, Id id, Id user) {
    const auto position = std::find_if(records.begin(), records.end(), [id, user](const auto& record) {
        return record.id() == id && record.owner() == user;
    });
    if (position == records.end()) throw ValidationError("Record not found.");
    return position;
}

template<class Records>
void eraseOwned(Records& records, Id id, Id user) {
    records.erase(findOwned(records, id, user));
}
}

AssistantController::AssistantController(Repository& repository, const PasswordHasher& passwords)
    : repository_(repository), passwords_(passwords), state_(repository.load()) {}

Id AssistantController::owner() const {
    if (!session_) throw ValidationError("Please log in first.");
    return *session_;
}

const User& AssistantController::activeUser() const {
    const Id userId = owner();
    const auto position = std::find_if(state_.users.begin(), state_.users.end(),
        [userId](const User& user) { return user.id() == userId; });
    if (position == state_.users.end()) throw StorageError("Account is missing.");
    return *position;
}

void AssistantController::checkUniqueness(const Profile& profile, Id except) const {
    const auto username = key(profile.username);
    const auto email = key(profile.email);
    for (const auto& user : state_.users) {
        if (user.id() != except &&
            (key(user.profile().username) == username || key(user.profile().email) == email)) {
            throw ValidationError("Username or email is already in use.");
        }
    }
}

void AssistantController::commit(State next) {
    repository_.save(next);
    state_ = std::move(next);
}

Id AssistantController::newId() const {
    if (state_.nextId == std::numeric_limits<Id>::max()) throw StorageError("Record ID limit reached.");
    return state_.nextId;
}

void AssistantController::registerAccount(const Profile& profile, std::string_view password) {
    if (signedIn()) throw ValidationError("Log out before registering another account.");
    profile.validate();
    validatePassword(password);
    checkUniqueness(profile, 0);
    auto next = state_;
    const Id id = newId();
    next.users.emplace_back(id, profile, passwords_.hash(password));
    next.nextId = id + 1;
    commit(std::move(next));
}

void AssistantController::logIn(std::string_view identity, std::string_view password) {
    if (signedIn()) throw ValidationError("Log out before logging in again.");
    const auto login = key(std::string(identity));
    for (const auto& user : state_.users) {
        const auto& profile = user.profile();
        if (login == key(profile.username) || login == key(profile.email)) {
            if (passwords_.verify(password, user.credential())) {
                session_ = user.id();
                shownReminders_.clear();
                return;
            }
            break;
        }
    }
    throw ValidationError("Invalid username, email or password.");
}

void AssistantController::logOut() {
    session_.reset();
    shownReminders_.clear();
}

Profile AssistantController::profile() const { return activeUser().profile(); }

void AssistantController::updateProfile(const Profile& profile) {
    const auto& user = activeUser();
    profile.validate();
    checkUniqueness(profile, user.id());
    auto next = state_;
    const auto index = static_cast<std::size_t>(&user - state_.users.data());
    next.users[index] = User(user.id(), profile, user.credential());
    commit(std::move(next));
}

void AssistantController::changePassword(std::string_view current, std::string_view replacement) {
    const auto& user = activeUser();
    if (!passwords_.verify(current, user.credential())) throw ValidationError("Current password is incorrect.");
    validatePassword(replacement);
    auto next = state_;
    const auto index = static_cast<std::size_t>(&user - state_.users.data());
    next.users[index] = User(user.id(), user.profile(), passwords_.hash(replacement));
    commit(std::move(next));
}

template<class Record>
std::vector<Record> AssistantController::owned(const std::vector<Record>& records) const {
    const Id user = owner();
    std::vector<Record> result;
    for (const auto& record : records) {
        if (record.owner() == user) result.push_back(record);
    }
    return result;
}

std::vector<Appointment> AssistantController::appointments() const { return owned(state_.appointments); }
std::vector<Task> AssistantController::tasks() const { return owned(state_.tasks); }
std::vector<Goal> AssistantController::goals() const { return owned(state_.goals); }
std::vector<Event> AssistantController::events() const { return owned(state_.events); }
std::vector<Budget> AssistantController::budgets() const { return owned(state_.budgets); }
std::vector<Expense> AssistantController::expenses() const { return owned(state_.expenses); }

template<class Record>
Id AssistantController::replace(Record record, Id editId, std::vector<Record> State::*member) {
    const Id id = record.id();
    auto next = state_;
    auto& records = next.*member;
    if (editId == 0) {
        records.push_back(std::move(record));
        next.nextId = id + 1;
    } else {
        *findOwned(records, editId, owner()) = std::move(record);
    }
    commit(std::move(next));
    return id;
}

Id AssistantController::saveAppointment(Id id, AppointmentDetails details, bool allowOverlap) {
    const Id user = owner();
    if (id != 0) findOwned(state_.appointments, id, user);
    Appointment candidate(id == 0 ? newId() : id, user, std::move(details));
    if (!allowOverlap) {
        std::string conflicts;
        for (const auto& existing : state_.appointments) {
            if (candidate.overlaps(existing)) {
                const auto& item = existing.details();
                conflicts += "\n  #" + std::to_string(existing.id()) + " " + item.title +
                    " (" + item.start + "-" + item.end + ")";
            }
        }
        if (!conflicts.empty()) throw OverlapWarning("Appointment conflicts with:" + conflicts);
    }
    return replace(std::move(candidate), id, &State::appointments);
}

Id AssistantController::saveTask(Id id, TaskDetails details) {
    return replace(Task(id == 0 ? newId() : id, owner(), std::move(details)), id, &State::tasks);
}

Id AssistantController::saveGoal(Id id, GoalDetails details) {
    return replace(Goal(id == 0 ? newId() : id, owner(), std::move(details)), id, &State::goals);
}

Id AssistantController::saveEvent(Id id, EventDetails details) {
    return replace(Event(id == 0 ? newId() : id, owner(), std::move(details)), id, &State::events);
}

Id AssistantController::saveBudget(Id id, BudgetDetails details) {
    return replace(Budget(id == 0 ? newId() : id, owner(), std::move(details)), id, &State::budgets);
}

Id AssistantController::saveExpense(Id id, ExpenseDetails details) {
    return replace(Expense(id == 0 ? newId() : id, owner(), std::move(details)), id, &State::expenses);
}

void AssistantController::remove(RecordType type, Id id) {
    const Id user = owner();
    auto next = state_;
    switch (type) {
        case RecordType::Appointment: eraseOwned(next.appointments, id, user); break;
        case RecordType::Task: eraseOwned(next.tasks, id, user); break;
        case RecordType::Goal: eraseOwned(next.goals, id, user); break;
        case RecordType::Event: eraseOwned(next.events, id, user); break;
        case RecordType::Budget: eraseOwned(next.budgets, id, user); break;
        case RecordType::Expense: eraseOwned(next.expenses, id, user); break;
    }
    commit(std::move(next));
}

Summary AssistantController::dashboard(const Filter& filter, std::string_view now) const {
    return Dashboard{}.generate(state_, owner(), filter, now);
}

std::vector<BudgetStatus> AssistantController::budgetStatuses(const Filter& filter) const {
    const Id user = owner();
    filter.dates.validate();
    validateText(filter.category, "Category", false);
    std::vector<BudgetStatus> results;
    for (const auto& budget : state_.budgets) {
        if (budget.owner() == user && budget.details().period.intersects(filter.dates)) {
            results.push_back(budget.summarize(state_.expenses, filter));
        }
    }
    return results;
}

std::vector<Event> AssistantController::dueReminders(std::string_view now) {
    const Id user = owner();
    if (!validDateTime(now)) throw ValidationError("The current date and time is invalid.");
    std::vector<Event> due;
    for (const auto& event : state_.events) {
        if (event.owner() == user && event.reminderDue(now) &&
            shownReminders_.emplace(event.id(), event.details().reminder).second) {
            due.push_back(event);
        }
    }
    return due;
}
}
