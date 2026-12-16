# Phase 3 tests

CTest runs the C++ acceptance executable. Tests AT01–AT14 use the same identifiers and inputs as Phase 2 Section 10. AT15–AT19 cover ownership, restart persistence, invalid data and storage-error handling, plus the performance target. Business-rule tests use an in-memory repository. The persistence and performance tests exercise the real Windows CSV adapter.

```powershell
ctest --test-dir build -C Release --output-on-failure
```

## Acceptance traceability and manual verification

Use a fresh directory with `personal_assistant.exe --data-dir demo-data`. The menus show the current record ID beside every item. For dashboard and reminder checks, use dates relative to the local machine clock.

| Test | Requirement / use case | Manual action | Acceptance criterion |
| --- | --- | --- | --- |
| AT01 | FR1 / UC01 | Register a valid account and attempt to reuse its username. | Creation is confirmed. The duplicate is rejected. |
| AT02 | FR2 / UC02 | Try an incorrect password, then log in with the correct password and log out. | Invalid credentials show a generic error. Login opens the dashboard. Logout returns to guest options. |
| AT03 | FR3 / UC03 | Edit the full name. Try changing the password with the wrong current password, then the correct one. | Profile shows the new name. Only the verified change allows login with the new password. |
| AT04 | FR4 / UC04 | Add an appointment, edit its title and time, then cancel and confirm deletion in separate attempts. | The list shows the edit. Cancel retains the item. Confirm removes it. |
| AT05 | FR5 / UC04 | Add 10:00–11:00, then try 10:30–11:30 on the same date. Decline once, then repeat and confirm. | Warning identifies the conflict before save. Decline leaves the list unchanged. Confirm stores the new appointment. |
| AT06 | FR6 / UC05 | Add a High priority task with status To Do. Use Update status to select In Progress. | Task is listed with its due date, priority and revised status. |
| AT07 | FR7 / UC06 | Create a goal, change its progress to 65 and then to 120. | The goal shows 65%. A validation message rejects 120, leaving 65% saved. |
| AT08 | FR8 / UC07 | Add an event later today with a reminder due within one minute. Stay signed in at the prompt. | Event and reminder appear in the list. The reminder appears once at its due time in that session. |
| AT09 | FR9 / UC08 | Create a monthly budget of 5000.00 with threshold 4000.00. | The budget list shows the saved period, amount and threshold. |
| AT10 | FR10 / UC08 | Record a 250.00 Food expense. Edit it to 275.50, restart and then delete it. | The edited value survives restart and disappears after confirmed deletion. |
| AT11 | FR11 / UC08, UC09 | Create a Food budget of 1000.00 with today's date in the period. Add 350.00 Food and 52.00 Transport. | Food budget shows 350.00 spent and 650.00 remaining. |
| AT12 | FR12 / UC08 | Use a separate 1000.00 budget with threshold 800.00. Add 800.00, then add 300.00 within that period/category. | Threshold warning at 800.00. Overspending warning at 1100.00, with -100.00 remaining. |
| AT13 | FR13 / UC09 | Add an upcoming appointment and event, a pending task, an active goal and a current budget. Open Dashboard. | Each item appears under its corresponding heading with correct values. |
| AT14 | FR14 / UC09 | Add expenses across two dates and categories. Use Filter dashboard with one date and one category. | Only matching financial records contribute. Other sections follow the date range. |
| AT15 | NFR2 / all private use cases | Create a record in account A. Log out, create account B and attempt to edit/delete account A's ID. | Account B cannot list, change or delete account A's records. |
| AT16 | NFR5, NFR7 / storage | Save an expense including a comma and quote; exit and restart with the same data directory. Try starting a second instance with that directory. | Original text persists and the second instance reports that the dataset is locked. |
| AT17 | NFR3, NFR7 / validation and failures | Try 2030-02-29, an end before the start, a zero expense and an amount with three decimal places. | Invalid values are rejected before saving. The automated case also simulates a repository write failure. |
| AT18 | NFR1 / performance | Run the AT18 automated fixture with 10,000 tasks. | Each measured view, add, edit and delete completes in under two seconds on the target computer. |
| AT19 | NFR7 / invalid storage | Run the AT19 fixture, which supplies an invalid row in an isolated CSV. | Loading reports an error and preserves the original file. |

For the budget cases, use a fresh data directory or distinct categories so expenses from earlier cases cannot affect later totals.

## Verification results

The Windows x64 Release build with MinGW-w64 GCC 13.1.0 passed all 19 CTest cases. On the test machine, the 10,000-record fixture measured 8 ms to view, 17 ms to add, 13 ms to edit and 14 ms to delete in a standalone AT18 run.

The executable also passed a console smoke test across three launches. The test supplied menu input and checked registration, rejected and successful login, overlap warning and cancellation, task status, 65% goal progress and rejection of 120%, budget alerts, dashboard filtering, persistence, delete confirmation and separation between two users. A separate interactive AT08 check scheduled a future reminder and verified that the message appeared while the console was idle at the menu prompt, without a keypress.
