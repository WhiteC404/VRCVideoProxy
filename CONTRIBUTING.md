# Development and release

Use the build and native tests described in README.md. Keep proxy changes confined
to the environment block supplied to CreateProcessW. Preserve the original Steam
launcher, its arguments and the rest of the parent's environment.

Do not add personal test logs, subscription URLs, API secrets, cookies or machine
paths to the repository. The package is assembled from an explicit install list;
probe/test executables are not installed.

## Local build and release

1. Update the version in `CMakeLists.txt` (`project(VRCVideoProxy VERSION X.Y.Z ...)`).
   CMake automatically generates `resources.rc` and `app.manifest` with matching
   version metadata during configure.
2. Build with MSVC (or MinGW-w64), run `ctest --output-on-failure`, and package
   with `cpack`.
3. Verify the packaged executable in Steam.
4. Generate a SHA-256 checksum for the ZIP in `<build-dir>\dist\` (for example
   `Get-FileHash -Algorithm SHA256` in PowerShell) before publishing a GitHub Release.

Do not overwrite an existing published tag for a new binary. Bump the version and
release a new tag instead. Hashes are not expected to match across different
compiler toolchains (MSVC vs MinGW-w64).

## Before releasing

- Run native tests and inspect the packaged files.
- Confirm the Steam launch option uses the native executable's full path.
- Confirm Bilibili and YouTube work with a real proxy client and the protected
  game launcher. Treat observed speedups as setup-specific.
- Note that the application does not govern all game traffic or the accelerator's
  routing. Keep this distinction in issue reports and release notes.
