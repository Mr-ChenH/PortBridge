# UI style audit: inconsistent control hierarchy

Reviewed the actual `PortBridge-soft-ui-macos-1` screenshots in light/dark modes and project settings, plus the native drawing implementation. The visual complaint is justified. Earlier functional and contrast checks did not establish that the design was coherent.

## Findings and corrections

| Finding | Evidence and effect | Correction |
| --- | --- | --- |
| A1 — Every button was an elevated pill | The shared paint filter drew paired shadows for navigation, toolbar icons, tabs, ordinary actions and primary actions. Almost every interactive item competed for attention. | Flat navigation/toolbar/segmented states; ordinary buttons use a 6px corner and quiet outline; primary actions retain solid system blue. |
| A2 — Painted surface was smaller than its label | `surface()` inset both edges by up to ~5px for shadow space while labels used the full widget rectangle. Small labels visually touched or extended beyond their raised face. | Paint the full control face, use native label geometry, stop translating the text and remove the decorative shadow inset. |
| A3 — Mixed materials and over-nesting | macOS system blue sat on repeated beveled capsules, nested outlined/raised cards and large gray editor wells. Metric labels touched the top of shadow-inset cards. | Keep macOS color roles, use restrained bordered panels, remove separate metric cards, lighten input/output wells, align corner rules. |
| A4 — Checkbox selection was ambiguous in standalone settings | The local stylesheet painted a filled blue indicator without a checkmark image; the main window supplied its own check asset, so behavior depended on parent. | Shared explicit antialiased check glyph for all themed windows, including dialogs; disabled checked state remains distinct. |
| A5 — Verification confused operability with visual quality | Prior tests proved keyboard/mouse behavior, bounds and text contrast, but did not reject an unselected nav pill or a missing checkbox glyph. | Add an image-based regression for quiet unselected navigation and explicit checkmarks in standalone themed dialogs, keeping all previous interaction and readability checks. |

This revision keeps the user's latest macOS color direction. It intentionally reduces the earlier heavy Soft UI material treatment to restore a consistent tool-workbench hierarchy. It does not attempt to reproduce macOS vibrancy, the native AppKit title bar or actual Cocoa widgets on Windows.

Existing transport ownership, HTTP/WS separation, requests, stored definitions, runtime values and sensitive-display semantics remain unchanged. Source and screenshot acceptance results will identify the final accepted executable separately from the earlier variants. Historical screenshots and release directories are preserved.

## Accepted final validation

Final executable: `dist/PortBridge-ui-style-audit-1/PortBridge.exe`. SHA256 `2a08f51884b03367b016eb7d5072886aff605cd646e71461480b92247e380954`. Complete CTest **13/13 passed**, 198.0s, 117 frozen source/config/test inputs unchanged. Native checks **10/10 passed** at scale factors 1/1.25/1.5, 311 screenshots. The independent deployment passed **12** startup captures (six pages, both themes) with only the Windows system PATH. Six matching before captures use the preserved prior macOS-color executable.

Focused visual regressions verify quiet unselected/non-hovered navigation, actual standalone checkbox ticks, keyboard/mouse/focus/disabled behavior and theme propagation. Existing input/placeholder contrast >=4.5, font/bounds, response visibility and compact receive-area checks remain unchanged. Three prior deployed executables retain their original hashes. No ZIP, clean-Windows acceptance, source commit or push is claimed.

Canonical evidence: `docs/validation/ui-style-audit/{result.json,final-03/,before/,deployed/,gallery.html}`, and `docs/validation/soft-ui/style-audit-final-03/`. Earlier failed attempts remain preserved. A missing-placeholder index in the intermediate shared QSS was caught and corrected; the navigation test uses an explicit idle state after resetting its hover animation and handles transparent grabs; a deliberately positioned screenshot dialog was clamped to its actual monitor work area without weakening the visibility assertion. An early full run with a pending source correction is explicitly rejected by its source-freeze result.
