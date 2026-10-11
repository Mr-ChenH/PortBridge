# HTTP request directory worker report

Task `task_3ec926f091a7`, Dispatch `ctx_1a57eb82cb28`.

Implemented the agreed native Qt C++17 request directory component and standalone QtTest source. All isolated tests pass; integrated page behavior and the central product build remain coordinator-owned.

## Files created

- `src/ui/http_request_library.hpp`: exact `portbridge::HttpRequestLibrary : QTreeView` contract, `RequestIdRole = Qt::UserRole`, `FolderRole = Qt::UserRole + 1`, all agreed methods and `requestActivated(QString)`, plus `clearCurrentRequest()`.
- `src/ui/http_request_library.cpp`: compact two-level `QAbstractItemModel`, cached metadata, visible-row delegate, category/search/filter/selection/theme behavior.
- `tests/test_http_request_library.cpp`: standalone QtTest executable source with its own `QTEST_MAIN` and generated moc include.
- `.pi/backend-api-workbench-tree-report.md`: this report.

No existing page/panel/tests, CMake, transport, parser, store, or other product file was edited. No commits, resets, stash, push, publish, or shared target builds were performed. The initially dirty checkout was preserved.

## Behavior and integration contract

Each category is an independent root model index, with its requests as children. Folder indexes have no request ID. `FolderRole` contains the canonical folder for both categories and leaves; the unclassified category uses an empty value and displays `未分类`. `requestCount()` counts matching leaves regardless of category collapse, and does not count categories. Category display counts reflect currently matching leaves.

Rows contain plain cached data, not per-row widgets. The delegate draws method text with semantic color, request name, elision, selection/focus styling and tooltip metadata. Body font is at least 14 logical pixels; rows are at least 40 logical pixels, with uniform heights. Painting/filtering perform no network, parser or filesystem reads. Method/name/path/folder/tags/definition source are cached from the supplied JSON at `setRequests` time. Definition source is searchable but not loaded.

A single user leaf click or non-repeating Enter emits exactly one `requestActivated(id)`. Category label clicks, branch clicks and folder Enter toggle only the category. Native Left/Right and Up/Down navigation work; arrows do not load requests. A complete double-click sequence suppresses the second release's duplicate activation. Programmatic selection, clear, rebuild, filter and theme updates emit no request activation.

The selected ID is independent of the current visible model index. A filter hiding the selected leaf keeps `currentRequestId()` and removes its visual selection; clearing the filter restores the matching ID. `setCurrentRequestId(oldId)` restores a cancelled navigation silently, including synchronously from a `requestActivated` handler. When the requested leaf is visible, explicit programmatic selection expands its category and scrolls to it. A data refresh preserves identity and the user's existing category fold state rather than reopening a deliberately folded category. If a selected ID is removed from the supplied project data, selection clears silently.

Fold state and selected ID are stored per project for the component lifetime. Search temporarily expands matching categories, ignores fold mutations as persistent state during search, survives rebuilding while search is active, and restores each project's normal fold state when cleared. Folder filtering does not erase remembered states for excluded categories.

## Edge cases

- Blank, whitespace-only and literal `未分类` folders share one canonical category, without duplicated requests. Empty and literal-unclassified folder filters are equivalent.
- Custom category names, including slashes and leading/trailing spaces, are preserved exactly; slash names are one category, not synthetic nested folders.
- Explicit project IDs filter strictly. Missing legacy project IDs belong to the project passed to `setRequests`; this component does not migrate or persist them. Missing kind defaults to HTTP; explicitly non-HTTP entries are excluded. The WS component is untouched.
- Request identity uses the supplied stable ID, not method, path, name or folder. Renaming or moving a request retains selection.
- Missing/empty IDs and non-object rows are skipped; repeated IDs contribute only the first matching HTTP row in the project, preventing ambiguous visible identity. Different IDs remain different leaves even if names/paths are equal.
- Empty searches, no matches, hidden programmatic restore, deleted selected IDs, switching projects while searching and fold restoration after rebuild are covered.
- Accessible tree naming and per-row accessible text/description are supplied; native tree selection/focus and branch controls remain available.

## Validation performed

Native Windows 11, Qt 6.8.3, MinGW GCC 13.1.0, C++17. Isolated direct build output directory:

`C:/Users/threeTeeth/AppData/Local/Temp/portbridge-http-library-41k3hhl3`

Used `C:/Qt/6.8.3/mingw_64/bin/moc.exe` on the component header and standalone test, then `C:/Qt/Tools/mingw1310_64/bin/g++.exe` with `-std=c++17 -O2 -Wall -Wextra`, Qt Widgets/Gui/Core/Test compile definitions and include directories, compiling only:

- `src/ui/http_request_library.cpp`
- temporary `moc_http_request_library.cpp`
- `tests/test_http_request_library.cpp`

Linked `Qt6Widgets`, `Qt6Gui`, `Qt6Test`, `Qt6Core`. Compilation completed successfully without diagnostics. Generated moc/object/executable/log artifacts are outside the shared build directory and product source tree.

Ran with `QT_QPA_PLATFORM=offscreen`, `QT_QPA_FONTDIR=C:/Windows/Fonts`, and explicit `QT_SCALE_FACTOR` values 1, 1.25 and 1.5. Every run exited 0 with **13 passed, 0 failed, 0 skipped**. This total includes init/cleanup, nine functional test entries and two performance data rows. `QAbstractItemModelTester` also checked model invariants during initial build, selection and data refresh.

| Scale | 512 populate/search/rebuild (ms) | 2000 populate/search/rebuild (ms) | Entire suite (ms) |
| --- | --- | --- | --- |
| 1 | 2 / 0 / 6 | 8 / 0 / 11 | 114 |
| 1.25 | 2 / 0 / 6 | 8 / 0 / 10 | 115 |
| 1.5 | 2 / 0 / 6 | 10 / 0 / 11 | 121 |

Zero-millisecond measurements indicate elapsed timer resolution, not zero work. Each performance phase asserts `< 1200 ms`; the threshold was not relaxed. Tests verify exact counts at 512/2000, selected identity through rebuilding, queued event servicing, unchanged bounded QWidget count and absence of index widgets. Existing performance fixtures were not altered.

Functional tests verify independent categories and exact leaf IDs/counts; project/kind exclusion; rename/move identity; category label and native branch toggles; keyboard fold/navigation/Enter; one activation per click/Enter and no double-click duplicate; normal clicks after double-click; silent programmatic selection and cancellation restore; case-insensitive method/name/path/folder/tag/source searches; hidden selected ID across searches/data refresh; folder-filter selection restoration; project-specific expansion/selection; blank/literal collisions and custom folders; malformed inputs and selection deletion; accessibility, 14px+ body, 40px+ rows, selected index and light/dark rendering.

Raw final QtTest logs remain in the isolated directory as `results-scale-1.txt`, `results-scale-1.25.txt`, `results-scale-1.5.txt`. Earlier `results.txt` records the initial duplicate activation failure. The test exposed Qt's second `clicked` emission on double-click release, which was fixed by suppressing the corresponding release; subsequent full runs passed. The first attempt's default QtTest console sink produced no terminal output, so all later runs explicitly wrote QtTest text logs and read those logs before claiming results.

## Remaining validation

The coordinator must run the CMake-wired target and integrated application suites once all owners settle, including existing dirty/active-context guards, raw transports/WS regressions, current project/environment integration, and the unchanged existing 1200 ms fixture. Offscreen software-scale tests validate the component's geometry and behavior; they do not constitute full-app native screenshot review or end-to-end business navigation proof. Header-ready, compile-ready and final validation status messages were sent to the coordinator before this report.
