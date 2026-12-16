# Phase 3 refined design

The model keeps the Phase 2 Section 11 classes and the Phase 1 functional identifiers. The main entry point wires the controller, view, storage and password hashing. Dates and times use validated local values with minute precision. Money uses integer cents to preserve exact totals and comparisons.

```mermaid
classDiagram
    class PersonalItem {
        <<abstract>>
        -Id id_
        -Id owner_
        -string title_
        +dashboardDate() string_view
        +visibleOnDashboard(now) bool
    }
    class Repository {
        <<interface>>
        +load() State
        +save(state)
    }
    class PasswordHasher {
        <<interface>>
        +hash(password) string
        +verify(password, credential) bool
    }
    PersonalItem <|-- Appointment
    PersonalItem <|-- Task
    PersonalItem <|-- Goal
    PersonalItem <|-- Event
    User "1" --> "0..*" PersonalItem : owns
    User "1" --> "0..*" Budget : owns
    User "1" --> "0..*" Expense : owns
    Budget "0..*" ..> "0..*" Expense : aggregates matching amounts
    ConsoleView --> AssistantController : actions
    AssistantController --> User : authenticates and updates
    AssistantController --> PersonalItem : authorizes CRUD
    AssistantController --> Dashboard : requests summary
    Dashboard ..> PersonalItem : uses virtual visibility and date
    Dashboard ..> Budget : calculates status
    AssistantController --> Repository : loads and saves
    AssistantController --> PasswordHasher : hashes and verifies
    Repository <|.. CsvRepository
    PasswordHasher <|.. CngPasswordHasher
```

## MVC and SOLID

| Responsibility | Implementation |
| --- | --- |
| Model | `model.hpp/.cpp` owns the entities, validations, conflict logic, budget arithmetic and dashboard selection. |
| View | `console_view.hpp/.cpp` manages menu input, messages, reminders and confirmation prompts. |
| Controller | `controller.hpp/.cpp` owns the active session, scopes record operations to its owner ID, invokes model rules and commits changes. |
| Infrastructure | `windows_storage.hpp/.cpp` contains the CSV repository and Windows CNG password adapter. |

- **Single responsibility.** Input and output, use-case orchestration, domain rules and persistence have separate entry points. Account authorization and data writes are consistent between console and test callers.
- **Open/closed.** Each subclass defines when it appears on the dashboard through the stable `PersonalItem` contract. Dashboard filtering reuses that contract for the four personal item types.
- **Liskov substitution.** Appointments, tasks, goals and events can all be read through a `PersonalItem` reference with shared identity, ownership, title and dashboard queries. A subtype determines its own visibility without changing the query contract.
- **Interface segregation.** The repository exposes load/save, and the password interface exposes hash/verify. Neither adapter needs console or dashboard operations.
- **Dependency inversion.** The controller receives both interfaces at startup. Automated tests inject memory storage and deterministic credentials for business rules, and exercise the real CSV and CNG adapters for persistence and password handling.

Encapsulation is demonstrated by private model fields, validated construction, read-only getters and controller updates. Inheritance, abstraction and polymorphism are demonstrated by `PersonalItem` and its subclasses. `Dashboard` calls the two virtual queries through a base reference.

## Business rules and refinements

| Decision | Rationale |
| --- | --- |
| Account and data scope | Usernames and emails are unique without ASCII case sensitivity. Profile edits preserve the owner ID. Password changes require the current password. The app limits access by the session owner on reads, updates and deletes. |
| Appointments | Appointments have a same-day start and end and must have positive duration. Intervals touching at one endpoint may coexist. An actual overlap for the same owner triggers a warning before any write. The user may expressly confirm, cancel and revise. Upcoming status is derived from the start time. |
| Tasks and goals | Task priority and status use the values shown in the interface. Explicit status changes can correct any state. Completed and cancelled tasks are removed from pending summaries. Progress accepts whole percentages from 0 through 100, with 100 treated as completed. |
| Event reminders | The reminder must be at or before the event. During a signed-in interactive console session, the view checks the local clock once per second while waiting for input. An eligible reminder is shown once per session until the event minute ends. If the person signs in after the reminder but before the event ends, the app can still show it at sign-in. |
| Budgets and expenses | Period bounds are inclusive. A budget may use a period, category, or both. Categories compare without ASCII case sensitivity. A qualifying expense can count toward several matching budgets. The threshold is an optional positive amount up to the budget limit and triggers at or above that amount. Overspending triggers above the limit. Expenses can be recorded without a budget. |
| Dashboard filters | The date range uses the appointment/event date, task due date, goal target date and expense date. Category applies to financial summaries. By default, the dashboard shows budget periods containing the current date plus category-only budgets. A selected range shows intersecting budgets and calculates totals from the intersection. The unfiltered expense total is all recorded spending. |
| Record lifecycle | Phase 2 appointment lifecycle states are represented by saved, upcoming or past appointments and explicit deletion. Expense lifecycle is draft input, saved record, edit and confirmed removal. Task states are stored explicitly. |
| Local persistence | The Windows app locks the dataset per process, writes and flushes a temporary snapshot and replaces the current file on success. Failed writes do not publish the candidate state. Wrong-version or corrupt CSV stops startup with a row-specific message. |
| Credential storage | Windows CNG uses salt generated by the OS and PBKDF2-HMAC-SHA-256. Each user gets a unique salt. Account ownership is enforced at the application boundary. Anyone with direct access to the local CSV can read the stored personal records, so use a private local data directory. |

### Key workflow

For appointment create or edit, the view gathers fields, the controller verifies ownership, the model validates the date and tests overlap, and the view shows any conflicts. The controller commits only after an accepted attempt. For an expense write, the controller commits the validated value and the view presents freshly computed budget totals and alerts.
