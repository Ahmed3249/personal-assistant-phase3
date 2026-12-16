#pragma once

#include "controller.hpp"

#include <filesystem>

namespace pa {
class CsvRepository final : public Repository {
public:
    explicit CsvRepository(std::filesystem::path directory);
    ~CsvRepository() override;
    CsvRepository(const CsvRepository&) = delete;
    CsvRepository& operator=(const CsvRepository&) = delete;

    State load() override;
    void save(const State& state) override;

private:
    std::filesystem::path directory_;
    void* lock_;
};

class CngPasswordHasher final : public PasswordHasher {
public:
    std::string hash(std::string_view password) const override;
    bool verify(std::string_view password, std::string_view credential) const override;
};
}
