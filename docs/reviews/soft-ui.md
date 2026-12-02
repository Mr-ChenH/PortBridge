# Soft UI native implementation acceptance

Historical acceptance for the initial Soft UI implementation. The later visual audit supersedes its visual design recommendations; see [ui-style-audit.md](ui-style-audit.md).

Implemented the user's Soft UI direction in native Qt Widgets. Actual UI screenshots and a comparison gallery are available at [Soft UI gallery](../validation/soft-ui/gallery.html). The runnable final deployment is `dist/PortBridge-soft-ui-2/PortBridge.exe`; SHA256 `145935576c24e12931fbc409e74965603432f3f64ce2041fea49848d000f504e`.

The shell and all major workspaces now share low-saturation light/lavender-violet surfaces, capsule controls, rounded raised/recessed cards, two-tone shadows and muted violet primary actions. Hover uses a 180ms OutCubic animation with one-pixel paint displacement; native mouse/key activation, focus, accessible names and hit rectangles stay intact. Request/response, settings and workflow nodes use the shared QPainter surface function. Input/output reading surfaces retain clear text and restrained depth. Existing type names and sensitive-value behavior remain intact.

The follow-up theme correction replaces the previously retained green accent and native blue control defaults with shared violet palette tokens in both light and dark modes. Native Accent, Highlight, Link, checkbox, menu, icon, workflow and HTTP controls are synchronized after Qt palette polish.

The raw workspace received accompanying compact-layout corrections: hide the entire metrics container, allocate a readable receive area, keep expansion margins consistent for restoration, and repair delayed Windows splitter allocation before child painting. No network, persistence or document I/O is performed by that layout repair. The shared button controller retains only short-lived animations associated with their buttons and leaves data-tree rows native.

Accepted final validation:

- Complete CTest **13/13 passed**, 175.87s driver elapsed, frozen **117** native source/config/test inputs unchanged; application unchanged during acceptance.
- Native Windows software scale factors **1, 1.25, 1.5**, **10** test invocations, all passed, **315** screenshots. Includes both themes, shell/HTTP/WS/workflow/library/capture pages, HTTP docs/debug/history/parameter editing/import panels, and project/environment configuration.
- Existing font >=14px, text/placeholder contrast >=4.5, response viewport visibility, receive-area minimum and strict small-window assertions retained. The added interaction regression checks hover/pressed/disabled rendered changes, fixed geometry, single mouse activation, keyboard Space and no transport bytes.
- Large-definition responsiveness retained the original `maxGap < 1200ms` requirement. Final offscreen fixture measured **223ms import**, **250ms update**, 2,000 operations / 512 requests / 5,554,794 bytes.
- Final isolated deployment completed **12** startup captures: six pages, two themes, with developer Qt variables removed and Windows system PATH only. Deployed EXE SHA matches the final build. This is not a clean-Windows machine claim; no ZIP extraction validation was performed and no ZIP is generated for this task.
- Gallery initial local links and all dynamic page/theme/scene image targets verified. Paired before/deployed startup captures use independent empty review configuration and identical requested page/theme/1440x1000 settings; fixture screenshots separately demonstrate real local test data.

Historical failures remain in the evidence tree. Early compile mistakes (removed workflow port color, missing soft-ui include), padding/contrast/viewport failures, stale hidden-layout allocation and split-restore failures were corrected. A build overlapped one intermediate CTest run and produced an executable-lock/invalid test launch; final build/test validation was sequential. An auxiliary 150% diagnostic also invoked an existing physical-screen-fit precondition which this monitor cannot meet; accepted logical-layout checks do not claim it passes. Hover verification now delivers explicit enter/leave events so an unrelated foreground test window cannot make an OS cursor move silently miss the target.

Canonical evidence: `docs/validation/soft-ui/{result.json,final/,native-final/,deployed/,gallery.html}`. Earlier `native-01`–`native-05`, diagnostics, build attempts, intermediate CTest results and `dist/PortBridge-soft-ui-1` are intermediate history, not the accepted executable. No source changes were committed or pushed by this styling task. The JSON viewer remains the separately delivered research prototype.
