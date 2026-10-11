# Legacy test hierarchy adaptation report

## Scope

This dispatch changed only:

- `tests/test_protocol_debug.cpp`
- `tests/test_http_projects.cpp`
- this report

No product source, CMake file, new test, fragment, build artifact, reset, stash, commit, push, or publication was changed. The final-01 logs under `docs/validation/backend-api-workbench/final-01/test-reports/` were preserved.

## Findings and changes

`ProtocolDebugTest::noFloatingControlsCoverTheEditor` previously required two direct visible children for both page modes. The current HTTP page intentionally has one direct visible child, `protocolWorkspaceSplitter`; that splitter contains the two visible workspace panes. The test now requires one direct visible HTTP child, a visible named splitter with exactly two visible panes, and still checks hit testing for the primary action and HTTP method control. WebSocket retains the original two-direct-child assertion and primary-action hit test.

The final-01 HTTP crash was caused by the action lookup scope. `HttpProjectPanel` creates `httpProjectNew` on its management `QMenu`, but `HttpProjectPanel::navigationWidget()` is inserted into the protocol page workspace layout. Qt reparents that navigation widget to the workspace library panel, so the menu/action is no longer a descendant of `HttpProjectPanel`; it remains reachable from `ProtocolDebugPage`. The test now resolves `httpProjectNew` from the page, verifies the pointer, and triggers it. The existing environment action lookup already used page scope and already verified its pointer, so no broader action changes were needed.

## Validation

- Source inspection confirmed the ownership/reparent path in `src/ui/http_project_panel.cpp` and `src/ui/protocol_debug_page.cpp`.
- `git diff --check -- tests/test_protocol_debug.cpp tests/test_http_projects.cpp` passed; Git emitted only its existing LF-to-CRLF working-copy notices.
- The existing executable `build/workflow-product/test_protocol_debug.exe` was run in isolation with `QT_QPA_PLATFORM=offscreen`, Qt/MinGW/serial-port DLL paths, and the old binary's `noFloatingControlsCoverTheEditor` filter. Its log reproduced the preserved final-01 failure (`Actual visible: 1`, `Expected: 2`), confirming the hierarchy diagnosis before the source-only adaptation.
- The existing executable `build/workflow-product/test_http_projects.exe` was run in isolation with the target filter. Its log reached the target after `initTestCase()` and the Qt size-hint warning, then reproduced the access violation/segmentation fault at the old unguarded panel-scoped action trigger, confirming the action-scope diagnosis.

The executables were not rebuilt after these edits, and no shared or post-settlement test run was performed. Consequently this report records source validation and reproduction evidence only; coordinator-owned compilation and CTest must validate the edited source after worker settlement.
