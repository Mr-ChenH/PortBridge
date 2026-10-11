# HTTP parameter scroll theme correction

Task: `task_fb0532ce1c1b`; dispatch: `ctx_f836d73eb07e`.

## Change

`src/ui/protocol_debug_page.cpp`, `ProtocolDebugPage::setDarkTheme`, now explicitly updates the HTTP-only `httpParametersScroll` viewport and content palette **after applying the page stylesheet**. Both get theme-specific `Window`/`Base` surfaces (`#171c1f` dark, `#ffffff` light), the existing `design::textPalette` text roles for all color groups, and background auto-fill. The HTTP branch constructs this named scroll area before the theme method can run.

This fixes the light surround and unreadable path description visible in `docs/validation/backend-api-workbench/final/native-1/workbench/workbench-dark-1024x768-debug-scale-1.png`. `QScrollArea::setWidget` enables content background filling, and the previous page theme updated text without updating the content's background palette. The global scroll-area stylesheet alone does not establish the content's surface.

No new stylesheet selectors, fonts, model/scroll/layout changes, I/O, response-body changes, or mode/WS behavior changes were introduced. Existing root library rendering and documentation/debug mode handling are preserved.

`tests/test_backend_api_updates.hpp`, existing `workbenchNativeScreenshots`, now samples the painted content/viewport margin in debug mode for both native size contexts and both themes. It requires a dark/light surface as appropriate, identical content/viewport margin pixels, a fully visible path description, and sufficient separation between the description's foreground and its actual surrounding background. Existing editing, scrolling, send-count, model, response and mode assertions remain intact.

## Verification

- `git diff --check -- src/ui/protocol_debug_page.cpp tests/test_backend_api_updates.hpp`: passed (existing Git LF/CRLF advisory only).
- Isolated render diagnostic in `C:/Users/threeTeeth/AppData/Local/Temp/portbridge-parameter-theme-ctx_f836d73eb07e/render_diagnostic.py`: passed using PySide6/Qt **6.11.1**, offscreen. It constructs a scroll content/label/table under an inherited root stylesheet and applies the same explicit palette/background updates through dark → light → dark transitions.
- An ordering diagnostic demonstrated that applying these palettes before replacing the page stylesheet fails: stylesheet polish restored `#efefef` content. The final implementation applies the palettes after stylesheet replacement; dark → light → dark passed with this exact ordering.
- Dark diagnostic: content/viewport `#171c1f`, description `#e5edee`, lightness separation 207; light diagnostic: content/viewport `#ffffff`, description `#213336`, separation 211. Table stylesheet rendering remains effective.
- Source inspection confirms theme changes target only the HTTP parameter scroll viewport/content; existing layout, data and mode logic are untouched by this worker.

## Remaining coordinator verification

No shared build or application test run was started, as required by the dispatch. The isolated diagnostic demonstrates Qt palette/render behavior, not a rebuilt application/native screenshot result; the application's available Qt runtime is 6.8.3. Coordinator should rebuild the stabilized source and run the existing `workbenchNativeScreenshots` native capture suite, confirming the parameter explanation and surround at dark/light 1024×768 and 1440×1000 and configured scale contexts. No commit, reset, push, stash or publication was performed.
