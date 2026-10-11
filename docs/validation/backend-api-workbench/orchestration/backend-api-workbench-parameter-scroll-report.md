# Backend API workbench R11: scrollable HTTP parameters

## Evidence and scope

Inspected the supplied native light debug screenshots at 1024x768, scale 1 and 1.5:

- `docs/validation/backend-api-workbench/native-1/workbench-light-1024x768-debug-scale-1.png`
- `docs/validation/backend-api-workbench/native-1.5/workbench-light-1024x768-debug-scale-1.5.png`

Both show the path `id`/`42` row clipped below its header, and the query toolbar obscuring the first query row near the request/response boundary. The HTTP parameters tab combined the path editor and query editor in an ordinary QWidget/QVBoxLayout, with no viewport to absorb overflow when the response pane retained its height.

This dispatch edited only `src/ui/protocol_debug_page.cpp`, `tests/test_backend_api_updates.hpp`, and this report. Prior empty-state changes and their report remain intact. No other component, parser/store/transport, MainWindow, CMake, font size, screen minimum, or existing timeout was changed. No shared build/test, commit, reset, stash, push, or publication was performed.

## Product changes

The HTTP parameters tab now contains `httpParametersScroll`, a frame-free, widget-resizable QScrollArea. Its content retains the existing path/query widgets and stretch factors. The content layout uses `QLayout::SetMinimumSize`, so Qt maintains each section's measured layout minimum and provides scrolling when their combined height exceeds the available viewport. The request/response splitter and response controls remain unchanged. The WebSocket parameters tab still uses its existing direct query widget.

Rows, keys, current values, signals, request identity, dirty state, serialization, validation and explicit Send wiring are unchanged. This is a container/layout change, with no hidden fields or font reduction and no increased minimum screen dimensions.

Coordinator follow-up `msg_abc17fbe3139` also requested a clear checked/current state for the existing documentation/debug controls. Scoped selectors in `ProtocolDebugPage::setDarkTheme()` now give those two buttons a flat base and a themed accent background, text and underline when checked. Normal font sizing and their exclusive selection/mode semantics remain unchanged; no new tabs were added.

## Native regression and capture path

Extended the existing `workbenchNativeScreenshots()` slot. Its `PORTBRIDGE_WORKBENCH_SCREENSHOT_DIR` opt-in skip semantics remain unchanged, and no new slot/moc registration is needed.

Before any business request, the test opens debug mode at requested 1024x768 and:

1. Confirms the HTTP scroll container is present, resizable, frame-free, and actually overflows vertically.
2. Scrolls the path value and required query value into view. It checks their entire cell rectangles against every ancestor, including table viewport, outer scroll viewport, tab, splitter and native window; a window hit-test must identify the real table viewport.
3. Uses mouse click/double-click to open each actual cell editor, then keyboard input and Tab commit to enter path `42` and query `sample`. The key cells must also be fully visible, and exported draft values/current request ID must match.
4. Scrolls to the query add/remove toolbar, checks ancestor clipping and real hit targets, clicks Add then Remove, and verifies the draft and original row data return unchanged.
5. Verifies stored requests/runtime values and stable request ID, no discovery/authentication activity, and zero business traffic/session entries before the explicit Send button click. After the click, exactly one request must contain `/users/42` and `q=sample` and produce a response.

The same field/toolbar exercise repeats in both themes at the requested 1024x768 capture context with traffic remaining at one. It confirms the response editor viewport remains fully visible. Existing mode captures now also verify the selected button, its unselected counterpart and the actual stacked page index.

Additional captures are emitted as `workbench-parameters-path`, `workbench-parameters-query`, and `workbench-parameters-toolbar`, with theme/context/scale suffixes plus a before-send set. The ordinary debug capture resets the outer parameter scrollbar to the top, so the path section and scroll container are visible without overlapping the response pane.

## Static validation and compile readiness

`git diff --check -- src/ui/protocol_debug_page.cpp tests/test_backend_api_updates.hpp` passed with only the checkout's existing LF-to-CRLF notice for the product file. All used Qt types/APIs are available through existing includes, and the test extends the existing registered slot in the included test header. No new include, link dependency or build-system update is required.

Ready for central compilation, CTest and native captures by the coordinator after settlement. This worker did not execute builds/tests or produce new native images; runtime success is not claimed. Central review should inspect the ordinary light/dark debug capture at 1024x768, the new path/query/toolbar views at scales 1 and 1.5, the response viewport, and the checked docs/debug distinction in both themes.
