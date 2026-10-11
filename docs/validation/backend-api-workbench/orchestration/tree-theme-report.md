# Native HTTP request directory theme fix

Task `task_23fd431f9cb1`, Dispatch `ctx_4d829cb99969`.

The native tree now renders a dark background, readable unselected labels and branches, a visible selected row, and the native dotted focus outline under representative MainWindow inherited styling. The final isolated QtTest suite passes on native Windows and offscreen platforms at scales 1, 1.25 and 1.5. Full-product capture remains coordinator-owned.

## Scope and implementation

Edited only the authorized product/test files:

- `src/ui/http_request_library.cpp`: changed `HttpRequestLibrary::setDarkTheme` only.
- `tests/test_http_request_library.cpp`: added a render regression with native/Fusion style data and the `QStyleFactory` include.
- `.pi/backend-api-workbench-tree-theme-report.md`: this report.

The screenshot `docs/validation/backend-api-workbench/native-1/workbench-dark-1024x768-debug-scale-1.png` showed a white native viewport despite dark text being configured. MainWindow's global `QWidget` stylesheet supplies text color, while its list/table background rule excludes QTreeView. Updating only `QPalette::Base` therefore did not control the actual native viewport background.

The setter now configures `Base`, `Window`, `AlternateBase`, `Text`, `WindowText`, `ButtonText`, `Highlight` and `HighlightedText`, including active/inactive/disabled groups, and explicitly sets the viewport's palette, `Base` background role and automatic background fill. A local QTreeView stylesheet declares background, alternate background, text and selection colors; its `item:selected` rule forces a visible selection fill rather than relying on native selection painting. The palette is applied after the local stylesheet so custom-painted request names receive the current theme colors.

Neutral colors match MainWindow's existing theme: dark surface `#171c1f`, alternate `#1d2428`, text `#e5edee`, selection `#21352f`; light surface `#ffffff`, alternate `#f3f6f6`, text `#213336`, selection `#e3f1eb`. Semantic method colors are unchanged. The stylesheet does not change item geometry, indentation, fonts, branch controls or focus outline, and the model/delegate/data/search/activation/size contracts are untouched. No product MainWindow, page, CMake or other source was edited; no shared build/test, commit, reset, stash or publishing action was performed.

## Render regression and verification

`themeRendersThroughParentStylesheet` renders real viewport images under a representative parent stylesheet with MainWindow's global QWidget text rule and list/table background rule. It tests the platform's default native style and Fusion, uses the same theme order as `MainWindow::applyTheme` (parent stylesheet then component setter), and cycles dark → light → dark. Each cycle tests actual keyboard focus and focus moved to the parent, checks background pixels, unselected folder/request text, visible native branch ink, a visibly distinct selection fill and readable selected text, then verifies selection identity and zero activation emissions. Images are normalized to logical pixel size for fractional-scale checks.

The final regression was also compiled with a temporary copy of the original setter, without changing repository source. It failed for both styles with an actual `#ffffff` viewport during dark mode: `original.txt` records **2 passed, 2 failed**, exit 2. This demonstrates that the regression catches the screenshot defect rather than merely reading `palette.color(Base)`.

Native Windows 11, Qt 6.8.3, MinGW GCC 13.1.0, C++17. Build used the Qt moc executable and direct `g++ -std=c++17 -O2 -Wall -Wextra -finput-charset=UTF-8`, compiling only the component, generated moc and standalone test, linking Qt6Widgets/Gui/Test/Core. Compilation completed without diagnostics. All generated files are outside the shared build directory.

Final artifacts directory:

`C:/Users/threeTeeth/AppData/Local/Temp/portbridge-tree-theme-qe0h44as`

`compile-command.txt` contains the exact compiler argv. `results-{platform}-scale-{scale}.txt` contains each final suite's text log; all six exited 0 with **15 passed, 0 failed, 0 skipped** and no warnings.

| Platform | Scale | 512 populate/search/rebuild ms | 2000 populate/search/rebuild ms | Suite ms |
| --- | --- | --- | --- | --- |
| offscreen | 1 | 1 / 0 / 6 | 7 / 0 / 8 | 118 |
| offscreen | 1.25 | 2 / 0 / 5 | 10 / 0 / 9 | 129 |
| offscreen | 1.5 | 2 / 0 / 5 | 7 / 0 / 9 | 137 |
| windows | 1 | 2 / 0 / 3 | 7 / 0 / 9 | 222 |
| windows | 1.25 | 2 / 0 / 4 | 7 / 0 / 10 | 252 |
| windows | 1.5 | 2 / 0 / 5 | 8 / 0 / 12 | 250 |

All original 1200 ms populate/search/rebuild/event-heartbeat assertions are unchanged. Existing identity, folder folding, keyboard/branch navigation, click/Enter/double-click activation, programmatic selection, filter/search, accessibility and bounded-widget tests also pass.

A temporary instrumentation copy of the final render test saved native/Fusion dark/light focused/unfocused PNGs in the artifact directory; `capture.txt` records **4 passed, 0 failed**, exit 0. Visually inspected `capture-native-dark-focused.png` and `capture-native-light-focused.png`: folder and request labels, semantic method badges, selected-row fill and dotted keyboard focus outline are readable. Measured native dark viewport/selection pixels are exactly `#171c1f` / `#21352f`; light pixels are `#ffffff` / `#e3f1eb`. Earlier native selection painting had nearly indistinguishable dark fill, which is why the final local `item:selected` rule and stronger rendered-fill assertion are present.

## Remaining coordinator work and limits

Rerun the central native app capture, especially the original 1024×768 dark debug screenshot, and the integrated suites after all owners settle. These isolated renders validate the actual native Qt paint path under representative parent styling, not the full application layout.

Keep the existing MainWindow theme order: apply the parent stylesheet, then invoke the component's `setDarkTheme`. An exploratory probe that reapplied a parent stylesheet after the setter without calling it again restored stale text palettes through Qt stylesheet repolishing; that alternate invocation order is not covered by this fix. MainWindow already follows the tested order, so no MainWindow stylesheet or integration edit is needed for the requested screenshot defect.
