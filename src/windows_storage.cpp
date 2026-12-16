#include "windows_storage.hpp"

#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <charconv>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <utility>

using namespace std;

namespace pa {
namespace {
using Row = vector<string>;
constexpr ULONG rounds = 600000;
constexpr string_view credentialPrefix = "pbkdf2-sha256-600000$";
using Salt = array<unsigned char, 16>;
using Digest = array<unsigned char, 32>;

template<size_t N>
string hex(const array<unsigned char, N>& bytes) {
    constexpr char alphabet[] = "0123456789abcdef";
    string result;
    result.reserve(N * 2);
    for (const auto byte : bytes) {
        result += alphabet[byte >> 4];
        result += alphabet[byte & 15];
    }
    return result;
}

template<size_t N>
bool unhex(string_view input, array<unsigned char, N>& bytes) {
    if (input.size() != N * 2) return false;
    for (size_t i = 0; i < N; ++i) {
        unsigned int value = 0;
        const auto* start = input.data() + i * 2;
        const auto result = from_chars(start, start + 2, value, 16);
        if (result.ec != errc{} || result.ptr != start + 2) return false;
        bytes[i] = static_cast<unsigned char>(value);
    }
    return true;
}

bool decodeCredential(string_view input, Salt& salt, Digest& digest) {
    if (input.substr(0, credentialPrefix.size()) != credentialPrefix) return false;
    input.remove_prefix(credentialPrefix.size());
    const auto separator = input.find('$');
    return separator != input.npos && unhex(input.substr(0, separator), salt) &&
        unhex(input.substr(separator + 1), digest);
}

Digest derive(string_view password, Salt salt) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr,
                                    BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) {
        throw StorageError("Windows password hashing is unavailable.");
    }
    Digest digest{};
    const auto status = BCryptDeriveKeyPBKDF2(algorithm,
        reinterpret_cast<PUCHAR>(const_cast<char*>(password.data())), static_cast<ULONG>(password.size()),
        salt.data(), static_cast<ULONG>(salt.size()), rounds,
        digest.data(), static_cast<ULONG>(digest.size()), 0);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) throw StorageError("Windows could not process the password.");
    return digest;
}

void writeRow(ostream& output, const Row& fields) {
    bool first = true;
    for (const auto& field : fields) {
        if (!first) output << ',';
        first = false;
        output << '"';
        for (char character : field) {
            if (character == '"') output << '"';
            output << character;
        }
        output << '"';
    }
    output << '\n';
}

Row readRow(string_view line) {
    Row result;
    size_t i = 0;
    while (i < line.size()) {
        if (line[i++] != '"') throw StorageError("Expected quoted CSV field.");
        string value;
        bool closed = false;
        while (i < line.size()) {
            const char character = line[i++];
            if (character == '"') {
                if (i == line.size() || line[i] != '"') {
                    closed = true;
                    break;
                }
                ++i;
            }
            value += character;
        }
        if (!closed) throw StorageError("Unclosed CSV field.");
        result.push_back(move(value));
        if (i == line.size()) return result;
        if (line[i++] != ',') throw StorageError("Expected CSV separator.");
    }
    throw StorageError("Incomplete CSV row.");
}

template<class Number>
Number integer(const string& field) {
    Number value{};
    const auto end = field.data() + field.size();
    const auto result = from_chars(field.data(), end, value);
    if (result.ec != errc{} || result.ptr != end) throw StorageError("Invalid stored number.");
    return value;
}

void checkSize(const Row& row, size_t expected) {
    if (row.size() != expected) throw StorageError("Wrong number of CSV fields.");
}

void appendRecord(State& state, const Row& row, set<Id>& ids, set<Id>& owners,
                  set<string>& identities) {
    if (row.size() < 3) throw StorageError("Incomplete stored record.");
    const auto& kind = row[0];
    const auto id = integer<Id>(row[1]);
    if (id <= 0 || id >= state.nextId || !ids.insert(id).second) {
        throw StorageError("Invalid or duplicate record identifier.");
    }
    if (kind == "user") {
        checkSize(row, 7);
        Salt salt{};
        Digest digest{};
        if (!decodeCredential(row[6], salt, digest) ||
            !identities.insert(key(row[2])).second || !identities.insert(key(row[3])).second) {
            throw StorageError("Invalid or duplicate account details.");
        }
        state.users.emplace_back(id, Profile{row[2], row[3], row[4], row[5]}, row[6]);
        owners.insert(id);
        return;
    }
    const auto owner = integer<Id>(row[2]);
    if (owners.count(owner) == 0) throw StorageError("Unknown owner in stored record.");
    if (kind == "appointment") {
        checkSize(row, 8);
        state.appointments.emplace_back(id, owner, AppointmentDetails{row[3], row[4], row[5], row[6], row[7]});
    } else if (kind == "task") {
        checkSize(row, 7);
        state.tasks.emplace_back(id, owner, TaskDetails{row[3], row[4], row[5], row[6]});
    } else if (kind == "goal") {
        checkSize(row, 7);
        state.goals.emplace_back(id, owner, GoalDetails{row[3], row[4], row[5], integer<int>(row[6])});
    } else if (kind == "event") {
        checkSize(row, 7);
        state.events.emplace_back(id, owner, EventDetails{row[3], row[4], row[5], row[6]});
    } else if (kind == "budget") {
        checkSize(row, 9);
        const auto threshold = row[8].empty() ? nullopt : optional<Money>(integer<Money>(row[8]));
        state.budgets.emplace_back(id, owner, BudgetDetails{row[3], integer<Money>(row[4]),
            {row[5], row[6]}, row[7], threshold});
    } else if (kind == "expense") {
        checkSize(row, 7);
        state.expenses.emplace_back(id, owner, ExpenseDetails{integer<Money>(row[3]), row[4], row[5], row[6]});
    } else {
        throw StorageError("Unknown CSV record type.");
    }
}

string serialize(const State& state) {
    ostringstream output;
    writeRow(output, {"personal-assistant-v1", to_string(state.nextId)});
    for (const auto& user : state.users) {
        const auto& p = user.profile();
        writeRow(output, {"user", to_string(user.id()), p.username, p.email, p.fullName, p.contact,
            user.credential()});
    }
    for (const auto& record : state.appointments) {
        const auto& d = record.details();
        writeRow(output, {"appointment", to_string(record.id()), to_string(record.owner()),
            d.title, d.date, d.start, d.end, d.description});
    }
    for (const auto& record : state.tasks) {
        const auto& d = record.details();
        writeRow(output, {"task", to_string(record.id()), to_string(record.owner()),
            d.title, d.dueDate, d.priority, d.status});
    }
    for (const auto& record : state.goals) {
        const auto& d = record.details();
        writeRow(output, {"goal", to_string(record.id()), to_string(record.owner()),
            d.title, d.description, d.targetDate, to_string(d.progress)});
    }
    for (const auto& record : state.events) {
        const auto& d = record.details();
        writeRow(output, {"event", to_string(record.id()), to_string(record.owner()),
            d.title, d.dateTime, d.reminder, d.description});
    }
    for (const auto& record : state.budgets) {
        const auto& d = record.details();
        writeRow(output, {"budget", to_string(record.id()), to_string(record.owner()),
            d.title, to_string(d.amount), d.period.from, d.period.to, d.category,
            d.threshold ? to_string(*d.threshold) : ""});
    }
    for (const auto& record : state.expenses) {
        const auto& d = record.details();
        writeRow(output, {"expense", to_string(record.id()), to_string(record.owner()),
            to_string(d.amount), d.date, d.category, d.description});
    }
    return output.str();
}
}

string CngPasswordHasher::hash(string_view password) const {
    Salt salt{};
    if (password.size() > 128 ||
        BCryptGenRandom(nullptr, salt.data(), static_cast<ULONG>(salt.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        throw StorageError("Unable to create a password credential.");
    }
    return string(credentialPrefix) + hex(salt) + "$" + hex(derive(password, salt));
}

bool CngPasswordHasher::verify(string_view password, string_view credential) const {
    Salt salt{};
    Digest stored{};
    if (password.empty() || password.size() > 128 || !decodeCredential(credential, salt, stored)) return false;
    const auto candidate = derive(password, salt);
    unsigned char difference = 0;
    for (size_t i = 0; i < candidate.size(); ++i) difference |= candidate[i] ^ stored[i];
    return difference == 0;
}

CsvRepository::CsvRepository(filesystem::path directory)
    : directory_(move(directory)), lock_(INVALID_HANDLE_VALUE) {
    error_code error;
    filesystem::create_directories(directory_, error);
    if (error) throw StorageError("Cannot create data directory: " + error.message());
    lock_ = CreateFileW((directory_ / L"assistant.lock").c_str(), GENERIC_WRITE, 0,
                         nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (lock_ == INVALID_HANDLE_VALUE) {
        throw StorageError("Cannot lock the data directory. Check permissions or close the other instance.");
    }
}

CsvRepository::~CsvRepository() { CloseHandle(lock_); }

State CsvRepository::load() {
    const auto path = directory_ / L"assistant.csv";
    error_code error;
    const bool exists = filesystem::exists(path, error);
    if (error) throw StorageError("Cannot inspect the data file: " + error.message());
    if (!exists) return {};
    ifstream input(path);
    if (!input) throw StorageError("Cannot open the data file.");
    State state;
    string line;
    size_t rowNumber = 1;
    try {
        if (!getline(input, line)) throw StorageError("Missing CSV header.");
        const auto header = readRow(line);
        if (header.size() != 2 || header[0] != "personal-assistant-v1") {
            throw StorageError("Unsupported data file version.");
        }
        state.nextId = integer<Id>(header[1]);
        if (state.nextId < 1) throw StorageError("Invalid next record ID.");
        set<Id> ids, owners;
        set<string> identities;
        while (getline(input, line)) {
            ++rowNumber;
            appendRecord(state, readRow(line), ids, owners, identities);
        }
        if (!input.eof() || input.bad()) throw StorageError("Read failed.");
    } catch (const runtime_error& failure) {
        throw StorageError("Data file row " + to_string(rowNumber) + ": " + failure.what());
    }
    return state;
}

void CsvRepository::save(const State& state) {
    const auto data = serialize(state);
    if (data.size() > numeric_limits<DWORD>::max()) throw StorageError("Data file is too large.");
    const auto temporary = directory_ / L"assistant.csv.tmp";
    const auto destination = directory_ / L"assistant.csv";
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw StorageError("Cannot open the temporary data file.");
    DWORD written = 0;
    const auto size = static_cast<DWORD>(data.size());
    const bool flushed = WriteFile(file, data.data(), size, &written, nullptr) &&
        written == size && FlushFileBuffers(file);
    CloseHandle(file);
    if (!flushed || !MoveFileExW(temporary.c_str(), destination.c_str(),
                                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
        throw StorageError("Could not save changes. Check the data directory and available space.");
    }
}
}
