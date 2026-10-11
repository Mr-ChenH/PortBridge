# Backend API workbench test-host moc fix

Status: **stable and ready for central build-03**. Isolated native moc on the real test host passes; this is not a claim that the product tests or central build passed.

Task: `task_a0b97c480737`; dispatch: `ctx_4d6a93477dda`.

## Scope and patch

Changed only `tests/test_backend_api.cpp` and this report. The host now follows its established declaration/body split: four dialog slots are explicitly declared inside the main `#ifdef Q_MOC_RUN`, and `test_backend_api_workbench_dialogs.hpp` is included only in the normal `#else`, alongside the responsive and updates fragments.

Exact patch against the host at dispatch start:

```diff
--- before/tests/test_backend_api.cpp
+++ after/tests/test_backend_api.cpp
@@ -152,8 +152,11 @@
   Q_OBJECT
   QTemporaryDir settingsDirectory;
 private slots:
-#include "test_backend_api_workbench_dialogs.hpp"
 #ifdef Q_MOC_RUN
+  void workbenchDocumentationHierarchyIsReadOnlyAndLazy();
+  void workbenchMergePoliciesCollapseAndRefreshCurrentRow();
+  void workbenchFileSourceWaitsForExplicitRead();
+  void workbenchDocumentationFormExamplesRequireUsableText();
   void workbenchRejectedLeafRestoresSelection();
   void workbenchFileExamplesPreserveUploadSelection();
   void workbenchSelectedFailureCancelAndOmittedStatus();
@@ -170,6 +173,7 @@
   void asynchronousImportCancellationAndContext();
   void documentationTabsRenderOnDemand();
 #else
+#include "test_backend_api_workbench_dialogs.hpp"
 #include "test_backend_api_responsive.hpp"
 #include "test_backend_api_updates.hpp"
 #endif
```

The existing B declarations and all host bodies are unchanged. The fragment bodies, static helpers, assertions, and 1200 ms timing remain intact because all three included fragments are byte-for-byte unchanged. No product files, other tests, CMake files, shared Ninja/autogen outputs, or build logs were edited; no reset, stash, commit, push, or publish was performed.

## Native moc check

Read the exact native moc command from `docs/validation/backend-api-workbench/build-02-driver.txt`. Execute its parsed argv directly against the real `tests/test_backend_api.cpp`; replace only the `-o` argument with an OS-temp path. All defines, include paths, `--include` pointing to the existing `moc_predefs.h`, and `--output-dep-file` are preserved.

Executable: `C:/Qt/6.8.3/mingw_64/bin/moc.exe` (generated file identifies Qt 6.8.3, revision 68).

Evidence directory: `C:/Users/THREET~1/AppData/Local/Temp/portbridge-real-host-moc-u2pgreln`.

- `test_backend_api.before.cpp`: original host backup, used only for comparison; moc input was always the real source.
- `state.json`: exact logged command, parsed baseline/final argv, exit statuses, slot checks, and protected file hashes.
- `host.patch`: exact patch above.
- `test_backend_api.moc` and `test_backend_api.moc.d`: isolated native output and dependency output.

Exact command reconstruction used for the native invocation:

```python
import pathlib
import shlex
import subprocess

root = pathlib.Path("C:/Users/threeTeeth/workSpace/github/PortBridge")
log = root / "docs/validation/backend-api-workbench/build-02-driver.txt"
line = next(
    line for line in log.read_text().splitlines()
    if line.startswith("C:/Qt/6.8.3/mingw_64/bin/moc.exe ")
)
argv = shlex.split(line)
argv[argv.index("-o") + 1] = (
    "C:/Users/THREET~1/AppData/Local/Temp/"
    "portbridge-real-host-moc-u2pgreln/test_backend_api.moc"
)
result = subprocess.run(argv, capture_output=True, text=True)
assert result.returncode == 0, result.stderr
```

Before the patch, the same real-source invocation with temp `before.moc` output exited **1** and reproduced:

```text
C:/Users/threeTeeth/workSpace/github/PortBridge/tests/test_backend_api.cpp:154:1: error: Parse error at ":"
```

After the patch, native moc exited **0**, with empty stdout/stderr. Inspection of generated metadata shows 39 private slots in the host. Each of the following ten workbench slots appears in the generated string metadata and has its `_t->slotName();` dispatch invocation:

| Slot | Metadata string | Dispatch invocation |
| --- | --- | --- |
| workbenchDocumentationHierarchyIsReadOnlyAndLazy | present | present |
| workbenchMergePoliciesCollapseAndRefreshCurrentRow | present | present |
| workbenchFileSourceWaitsForExplicitRead | present | present |
| workbenchDocumentationFormExamplesRequireUsableText | present | present |
| workbenchRejectedLeafRestoresSelection | present | present |
| workbenchFileExamplesPreserveUploadSelection | present | present |
| workbenchSelectedFailureCancelAndOmittedStatus | present | present |
| workbenchMainWindowShortcutRouting | present | present |
| workbenchNavigationDraftAndHistory | present | present |
| workbenchNativeScreenshots | present | present |

A local evidence script initially failed when Python's default GBK decoder read the UTF-8 host, after moc had already succeeded. Explicit UTF-8 decoding corrected the evidence check without any additional source change; all metadata and preservation assertions then passed.

## Preservation checks

SHA-256 equality before/after was verified for:

| Protected file | SHA-256 |
| --- | --- |
| tests/test_backend_api_workbench_dialogs.hpp | c31109b1e13588db9d40aad992293f823f29ebbb1347ceb985e796335e8d1df8 |
| tests/test_backend_api_responsive.hpp | 07ea7c54b2e8cb028fcb0212eea3eb0a9757003681625b4f6440b93d6318601e |
| tests/test_backend_api_updates.hpp | 1c2f0fdd7f1972fc6a5344044dafccbf5acefbe6626bf0f2fc063b219bcc31ca |
| docs/validation/backend-api-workbench/build-01-driver.txt | 566f45f85379d9c8367021ed8c3a32e29dde4ae1a766a46800e7de920ba1cdb2 |
| docs/validation/backend-api-workbench/build-02-driver.txt | e23e24f9abae5d80932b456e91324e7fd1cd9a20926b21b63d0b11d9317ac3d4 |

## Limits and next step

This validates the real host's native moc integration and preservation of slot registration. No synthetic host was used. No C++ syntax-only check, linking, runtime test, product test, shared Ninja build, or shared autogen invocation was run. The coordinator owns central build-03 and subsequent runtime acceptance; source edits for this task are complete and stable.
