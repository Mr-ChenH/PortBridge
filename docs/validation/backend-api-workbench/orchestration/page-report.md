# Native HTTP workbench page integration

Worker B · task_e2a59f4a3c6a · dispatch ctx_9f682b6fb717

Implemented the first two researched stages in existing native Qt widgets, integrating worker A's `HttpRequestLibrary` and worker C's unchanged `HttpDocumentationView` API. Preserved the previously dirty implementation, transport/store/parser/auth code and separate WebSocket `QListWidget` behavior; no reset, stash, commit or publication was performed.

- HTTP library now uses true folder/leaf indexes and stable request IDs. Single-click/Enter opens only the requested leaf. Active requests and save/discard/cancel guard transitions restore the editor's selected ID; reopening the same ID leaves the draft intact. Search is delegated directly to the tree without rebuilding the store catalogue.
- HTTP sidebar uses an adjustable splitter, default 280 DIP with persistent width and collapse state. Its collapse control remains visible, and Ctrl+K restores the directory before focusing search. Project navigation dominates the left pane; environment/configuration lives above the workspace. Project definitions/source/sync/import/export/classification and existing administration remain reachable from the project menu.
- Current request title, breadcrumb, stable ID property and saved/dirty state follow the same editor. Name/folder widgets retain object names inside a native metadata dialog whose cancel restores values and dirty state. Existing request import/export/delete/new/sequence operations remain accessible through the request menu.
- `httpWorkspaceModes` is a genuine `QStackedWidget`. Associated imported requests default to read-only docs; free requests default to debugging. Per-ID mode memory does not replace or serialize editor/runtime values. Docs shortcuts cannot send: an application `ShortcutOverride` filter consumes Ctrl+Enter in documentation. The existing explicit public `triggerSend()` contract enters debug before sending; visible primary send remains guarded by debug mode.
- HTTP response uses the full detail width until history is opened from its header action. History is scoped by saved request identity, or an ephemeral identity for an unsaved draft, and metadata is pruned against the bounded session history. Original record environment and current environment are separately labelled. The existing immutable operation/snapshot check still controls sent-request preview; old records cannot borrow the latest Authorization. Raw bytes/HEX, masking, copy/export, assertions, extraction and token transport stay on the existing paths.

## Native regression/evidence additions

`BackendApiTest::workbenchNavigationDraftAndHistory` checks true category nodes/leaf IDs, single-click/Enter identity, search/collapse silence, dirty cancel/discard/save, metadata cancel/save, active selection restoration, mode/draft/runtime preservation, docs Ctrl+Enter protection, hidden-history opening, original/current environment labels, default sensitive masking and visible values, old snapshot rejection, menu reachability and failed storage preservation.

`BackendApiTest::workbenchNativeScreenshots` uses an actual `MainWindow`, imports a loopback fixture, performs one explicit real HTTP send, and captures dark/light docs/debug/history at 1440×1000 and 1024×768. Project-menu/source overlays are composed solely from the real native widget pixels onto the real MainWindow capture, with separate original panel captures. It takes `PORTBRIDGE_WORKBENCH_SCREENSHOT_DIR` or the existing `PORTBRIDGE_BACKEND_API_SCREENSHOT_DIR`, and filenames include `QT_SCALE_FACTOR` for the coordinator's 1/1.25/1.5 runs.

Existing HTTP list assertions in `test_backend_api_updates.hpp`, `test_http_projects.cpp`, and HTTP branches of `test_protocol_debug.cpp` now count tree leaves instead of using a fake flat list. WebSocket assertions still use `QListWidget`. Worker C's `test_backend_api_workbench_dialogs.hpp` is included in `BackendApiTest` private slots with its own moc branch. The existing 2000-operation/512-request fixtures and 1200 ms limit are unchanged.

## Validation and limits

Compile-ready status sent to the coordinator. Targeted clang-format and `git diff --check` passed. Shared compilation, native test execution, screenshots, performance measurements and independent review remain coordinator-owned and were not run concurrently by this worker. This is a single-editor implementation with mode memory, not a multi-draft manager; record environment names are retained only within the bounded current session.

Modified: `src/ui/protocol_debug_page.cpp`, `src/ui/http_project_panel.cpp`, `src/ui/http_project_panel.hpp`, `tests/test_backend_api.cpp`, `tests/test_backend_api_updates.hpp`, `tests/test_http_projects.cpp`, `tests/test_protocol_debug.cpp`, and this report.
