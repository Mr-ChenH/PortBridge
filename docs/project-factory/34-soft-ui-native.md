# PortBridge native visual system

The current visual direction is a restrained macOS-like tool workbench. It uses neutral system-gray surfaces, system blue for primary actions and selections, flat navigation/toolbar controls, and a consistent light/dark hierarchy. This supersedes the earlier experiment that combined macOS colors with heavy Soft UI embossing.

## Shared rules

- Light canvas `#f2f2f7`, surface `#ffffff`, editor well `#fafafa`, ink `#1d1d1f`, secondary `#5c5c60`, accent `#007aff`. Dark canvas `#1c1c1e`, surface `#2c2c2e`, editor well `#242426`, ink `#f5f5f7`, secondary `#98989d`, accent `#0a84ff`.
- Navigation, tools and view selectors are flat by default. Hover adds a quiet neutral surface; selection adds a restrained tint with readable foreground. Main actions use a solid blue face. Ordinary actions use a thin outline and 6px corners.
- Data editors remain calm, nearly flat reading surfaces. Panels use a light border and up to 8px corners. Metrics use typography and dividers instead of separate embossed cards. No dense repeated inner/outer shadow lobes.
- Native labels use the full allocated rectangle. Hover and press update colors over 180ms without shifting geometry or label baselines. Keyboard focus gets an explicit outline; mouse clicks do not leave a persistent keyboard focus ring.
- All themed checkboxes, including standalone dialogs, use an explicit checked glyph. Checked/unchecked, disabled, selection and keyboard focus remain visually distinct.
- Error, warning, RX/TX and method/category colors retain their semantic meanings. The sensitive-value switch still controls display only.

## Implementation

`src/ui/soft_ui.{hpp,cpp}` keeps the shared color tokens, palette propagation, style fragments, panel rendering and button-state controller. The original file/namespace name remains for source compatibility. The controller categorizes controls by their existing properties and leaves native activation, shortcuts, accessible names, hit areas and tab order intact. Native palette Accent/Highlight/Link roles are reapplied after Qt polish/palette updates. Button labels are drawn through an owned Fusion label style so an older per-page QSS color cannot override selected or disabled foregrounds.

The shared rules cover the shell, communication workspace, HTTP/WebSocket pages, documentation, environment settings, backend import/merge/sync/OAuth dialogs, profile/type cards and workflow. Existing compact-layout corrections, bounded data previews, immutable history and network ownership protections remain intact.

## Audit and acceptance

The visual review is recorded in `docs/reviews/ui-style-audit.md`, with actual paired captures and final validation in `docs/validation/ui-style-audit/`. Prior functional/readability acceptance did not establish visual coherence; the new review checks hierarchy and actual checked glyphs as well as interaction, bounds and contrast. Earlier release directories and failure evidence remain preserved. This is a native Qt Widgets design using macOS-like conventions, not a claim of native Cocoa controls or platform vibrancy on Windows.
