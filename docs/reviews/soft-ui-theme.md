# Soft UI macOS color correction

Historical acceptance for `PortBridge-soft-ui-macos-1`. The subsequent visual audit and current design rules are in [ui-style-audit.md](ui-style-audit.md).

The requested direction is now macOS-like rather than violet or engineering blue-gray: neutral system-gray surfaces, a clear Apple-style system blue Accent, restrained black/white text hierarchy and semantic red/orange states. The Soft UI shadows, rounded controls and pressed states remain in place.

## Palette

Light mode uses canvas `#f2f2f7`, white surface `#ffffff`, recessed input `#e5e5ea`, ink `#1d1d1f`, muted text `#5c5c60` and system blue `#007aff`. Dark mode uses `#1c1c1e`, `#2c2c2e`, `#242426`, `#f5f5f7`, `#98989d` and `#0a84ff`. Selection is a light blue tint in light mode and a blue-gray selection surface in dark mode. Error and warning colors remain semantic.

The common palette now drives `QPalette::Accent`, `Highlight`, `HighlightedText`, `Link`, `LinkVisited`, text, placeholder, disabled, tooltip and surface roles. An application event filter reapplies Accent/Highlight/Link after Qt polish and palette changes, preventing native Windows/Fusion controls from reverting to default blue or another system color. Custom painters in the shell, HTTP request library, workflow presentation/canvas, protocol status, documentation, settings and dialogs use the same tokens.

## Validation

- `softUiThemeColorsReachNativeControlsAndPainting` checks actual native palettes and rendered pixels for primary buttons, checked checkboxes, brand icons and HTTP send controls in light/dark themes. It now checks system-blue pixels rather than violet pixels.
- Full CTest: **13/13 passed**, 189.51s on the final macOS-color run.
- Native checks: **10/10 passed** at scale factors 1, 1.25 and 1.5, with 315 screenshots.
- New executable: `dist/PortBridge-soft-ui-macos-1/PortBridge.exe`, SHA256 `5b28409924f8e81947b69ce645f83ac973af1e6b1520f427d6dfcc56d3c34acd`.
- Deployment startup: 12/12 page/theme combinations passed with Qt development variables removed and only the Windows system PATH. Clean-Windows and ZIP extraction are not claimed.
- Actual corrected screenshot: `docs/validation/soft-ui-theme/macos-deployed/workspace-light.png`.

Earlier deployed variants remain in their original isolated directories. This macOS-color correction is local and uncommitted; no commit or push was performed.
