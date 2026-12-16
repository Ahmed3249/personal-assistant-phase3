# Personal Assistant | Phase 3

Software Engineering Course Project · Fall 2026  
Team / TA name as recorded in Phases 1–2: Randa_Ayman_A_Elbehery  
Student IDs: 20230018, 20220789, 20220976, 20230259, 20240080

A C++17 desktop console prototype for managing private accounts, appointments, tasks, goals, events, budgets, expenses and dashboard summaries. It runs offline and saves records to a local CSV file.

## Build and run

Requirements: Windows 10 or 11, CMake 3.20+, and a C++17 compiler such as Visual Studio 2022 with Desktop development with C++, or MinGW-w64.

In PowerShell from the project root, using Visual Studio:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022"
cmake --build build --config Release
.\build\Release\personal_assistant.exe
ctest --test-dir build -C Release --output-on-failure
```

For MinGW-w64, put its `bin` directory on PATH and use a separate build directory:

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\personal_assistant.exe
ctest --test-dir build --output-on-failure
```

You can also open the project folder in CLion and use its bundled MinGW toolchain. Select `personal_assistant` in the run configuration list to open the application. Select `acceptance_tests` to run all 19 tests. To run one case, enter its ID (such as `AT05`) as the program argument for that configuration.

An optional `--data-dir DIRECTORY` argument to `personal_assistant` selects a different storage directory. The default is `assistant-data` relative to the working directory. Use a separate directory for demos.

## Quick demo

1. Register with a username, email, full name and a password of at least eight characters, then log in.
2. Add an appointment from 10:00 to 11:00 and try to add a second appointment from 10:30 to 11:30 on the same date. Review the warning before deciding whether to save.
3. Create a task and update its status using option 4 in Tasks. Create a goal and update its progress to 65%.
4. Add a budget of 1000.00 with a threshold of 800.00 covering today's date. Record expenses of 800.00 and 300.00 inside the budget period. The expense screen shows the threshold alert first, then an overspending alert and a negative remaining balance.
5. Return to the dashboard and select option 9 to filter by a date range and finance category. Restart the app and log back in to see the saved records.

Use `YYYY-MM-DD` for dates, `HH:MM` for 24-hour times and a decimal point for amounts. At least one of a budget period or category is required. Use menu option 10 to review all budget statuses and spending alerts.

## Design and testing

- [Refined design and SOLID decisions](docs/design.md)
- [Phase 2 acceptance traceability and manual test cases](docs/testing.md)
- [Automated test source](tests/acceptance.cpp)
