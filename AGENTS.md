# Repository Guidelines

## Build environment

- Target Windows x64. The validated toolchain is Visual Studio 2026 (generator 18) with MSVC 19.50 or newer. CMake checks the target platform, MSVC version, and x64 compiler architecture. Adding another supported toolchain requires build and test results on that toolchain.
- Use CMake 4.3 or newer and exactly Qt 6.11.1 with Core, Widgets, and Network. Use a Qt build compatible with the selected compiler. All C++ targets require `cxx_std_23` with `CXX_EXTENSIONS OFF`.

For the reference build, set the PowerShell environment variable `Qt6_DIR` to the local Qt installation’s `lib/cmake/Qt6` directory. Run from the repository root.

```powershell
cmake -S . -B build/windows-x64 -G "Visual Studio 18 2026" -A x64 "-DQt6_DIR=$env:Qt6_DIR"
cmake --build build/windows-x64 --config Debug
ctest --test-dir build/windows-x64 -C Debug --output-on-failure
```

Launch `build/windows-x64/bin/Debug/AttendanceApp.exe` for UI checks. Build Release with `cmake --build build/windows-x64 --config Release`. Install a standalone distribution with `cmake --install build/windows-x64 --config Release --prefix "$PWD/build/package"`.

## Source and resources

- Place public headers in `Core/<feature>/` and implementations in `Core/<feature>/src/`. Include project headers relative to `Core/`, for example `"Attendance/WorkTimeCalculator.h"`.
- Register new sources and public headers in `Core/CMakeLists.txt`. Put shared `Q_OBJECT` classes in matching headers registered with the target. Implementation-local Qt classes may live in a `.cpp` file.
- Register Qt runtime assets in `resources/resources.qrc` and native Windows resources through the `.rc` and CMake configuration. Keep test fixtures with their tests.
- Format touched C++ files with clang-format 22 and the repository `.clang-format`. Use PascalCase for classes, camelCase for functions and locals, and `m_` for member variables.

## Validation

Changes to compiled targets require a successful Debug build and a passing CTest suite. Extend the test executable that owns the behavior. Each top-level `tests/*.cpp` becomes a separate executable, so add one only for a distinct test domain.

| Changed behavior | Additional checks |
| --- | --- |
| UI | Launch the app and exercise the affected workflow. Check light and dark themes for color changes and a constrained window for layout changes. |
| Persistence | Use isolated `QSettings` data. Reopen saved records and settings. For format changes, cover migration from the previous format and recovery from an incomplete or corrupt write. |
| Work-time calculations | Cover the affected boundaries, such as invalid ranges, breaks crossing work hours, and overtime offsets. |
| Startup or single-instance handling | Verify first launch and activation of the existing window on a second launch. |

For documentation-only changes, verify affected claims against source, CMake, and tests. A rebuild is optional.

## Documentation and commits

- Keep `Readme.md` in UTF-8. Update it when a documented feature, dependency, or module responsibility changes. Distinguish a record’s saved schedule from rules applied to historical statistics.
- When changing the supported toolchain, update this guide, affected commands, and documented requirements together. Update CMake in the same commit when its checks change.
- Give each commit one reviewable purpose and an imperative subject with a bracketed type, for example `[fix] preserve the saved schedule`. Include the implementation, its regression tests, and any required registration or migration. Each commit must build and pass its focused tests.
- Separate independently useful refactors and bulk formatting from behavior changes. Stage explicit paths or hunks and inspect `git diff --cached`. Exclude generated output (`build/`, `bin/`), IDE metadata, machine-specific paths, and user attendance data.
- In pull requests, describe the behavior change and its validation. Include before-and-after screenshots for visible UI changes.
