# Backend API workbench directory empty-state and reopen affordance

## Scope and observed defect

This dispatch changed only `src/ui/protocol_debug_page.cpp`, the existing navigation regression in `tests/test_backend_api_updates.hpp`, and this report. Existing checkout changes were preserved; no shared build/test, reset, stash, commit, push, or publication was performed.

Inspected the existing native scale-1 captures:

- `docs/validation/backend-api-workbench/native-1/workbench-light-1440x1000-docs-scale-1.png` shows GET and POST request leaves while the bottom label says the current category has no requests.
- `docs/validation/backend-api-workbench/native-1/workbench-sidebar-collapsed-panel-light-1024x768-scale-1.png` shows the reopen button centered vertically in an otherwise empty column.

The collapse handler previously restored every member of `libraryContents`, including `libraryEmpty`, unconditionally. This bypassed the filtered matching-leaf count already used by search and library refresh. The sole visible toggle also inherited the vertical surplus-space distribution of its layout row when the directory was hidden.

## Changes

The toggle handler now restores `libraryEmpty` only when the directory is expanded and its current matching request count is zero. HTTP uses `HttpRequestLibrary::requestCount()`, which already counts filtered matching leaves including leaves in collapsed categories; the existing WebSocket list uses its current count. Label text, search, category selection, request data, current request, and model are preserved: collapse/reopen does not refresh or rebuild the directory or invoke activation/business calls.

The toggle is inserted into its existing layout row with `Qt::AlignTop`. This places the reopen affordance at the row's top when it is the only visible item. Alignment is applied to that item rather than to the entire sidebar layout; the expanded directory retains its existing stretch factor of 1 and continues to take the available height. The accepted `restoreSidebarWidth()` calculation using the actual panel `minimumSizeHint()` remains unchanged, as do fonts and minimum widths.

## Regression extension

Extended `workbenchNavigationDraftAndHistory()` in the existing included test header; no new test slot, test registration, or build-system change is required. It now actually clicks collapse/reopen for:

- An empty project before import.
- A populated tree with a collapsed category, preserving category expansion.
- A populated search result and an empty search result.
- A custom category filter, both populated and empty when combined with search.
- A selected, saved request after its identity/category change.

Every cycle checks empty-label visibility and unchanged label text, filtered count, search text, category selection, selected/current request ID, exported draft, request data, runtime variables, activation-signal count, no local-server traffic, and empty business/discovery/authentication session histories. Collapsed button geometry must keep the same top coordinate as the expanded control.

## Compile readiness and remaining validation

Source review confirms the used Qt APIs and session/store accessors are already available in the test translation unit, including `QSignalSpy`; no additional includes or link dependencies are introduced. `git diff --check -- src/ui/protocol_debug_page.cpp tests/test_backend_api_updates.hpp` passed, with only the checkout's existing LF-to-CRLF notice for the product file. The test header is already included by `tests/test_backend_api.cpp` and extends its existing registered slot.

Ready for the coordinator's central compilation and CTest/native capture run after settlement. This worker did not compile or execute tests, so runtime success and new screenshots are not claimed. Recheck the expanded light 1440x1000 documentation capture for absent empty text with existing leaves, and collapsed panels in both themes/scales for a top-positioned, fully visible reopen control; retain the existing minimum-size-hint and panel/window containment assertions.
