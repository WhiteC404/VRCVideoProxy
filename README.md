# VRC Video Proxy

[简体中文](README.zh-CN.md)

A small native Windows launcher for giving VRChat and its child processes an
explicit HTTP proxy environment. YouTube can use a local HTTP proxy while selected
Bilibili and resolver domains bypass that HTTP proxy.

It is a C++ replacement for a per-launch PowerShell workaround. End users run one
`.exe`: no PowerShell, Python, .NET runtime installation or administrator rights.

## Use

1. Extract the Windows x64 ZIP into a permanent, writable folder.
2. Keep Steam logged in, start your proxy client and enable game acceleration if
   you use it. The default HTTP/mixed proxy endpoint is `http://127.0.0.1:7890`.
3. Double-click `VRCVideoProxy.exe`. Edit the proxy URL or direct-domain list if
   necessary, then choose **保存并复制启动选项** (Save and copy Steam launch option).
4. Paste the copied line into Steam → VRChat → Properties → General → Launch
   Options. Keep any existing game options after `%command%`.
5. Start VRChat through Steam normally. The wrapper launches the original
   executable and arguments supplied by Steam, including its protected startup chain.

For example, after extracting to `D:\Tools\VRCVideoProxy`:

```text
"D:\Tools\VRCVideoProxy\VRCVideoProxy.exe" %command%
```

Always use the complete executable path. Changing the launcher or config requires
restarting VRChat. The wrapper does not change already running game processes.

To undo, restore your previous Steam launch options and restart the game.

## What it changes

Only the new child process's environment is changed:

| Variable | Purpose |
|---|---|
| `HTTP_PROXY`, `HTTPS_PROXY`, `ALL_PROXY` | Explicit local HTTP proxy endpoint |
| `NO_PROXY` | Comma-separated domains that bypass the application HTTP proxy |

Other environment variables, Unicode paths, empty arguments, quoting and the
original launcher's exit code are preserved. The working directory is the
original executable's directory.

Applications must support these proxy environment variables for them to take
effect. This does not implement a VPN or change UDP routing. With TUN enabled,
traffic that bypasses the HTTP proxy may still enter the TUN interface. UU and
other accelerators continue using their own interception and routing policies.
Keep the video result separate from the game's real-time ping.

The program makes no network requests itself. It does not modify the registry,
global/user environment, Steam files, game binaries, yt-dlp, anti-cheat settings or
proxy subscriptions. It does not collect logs or send telemetry.

## Configuration

`VRCVideoProxy.ini` sits beside the executable. It is a UTF-8 text file with two keys:

```ini
proxy_url=http://127.0.0.1:7890
no_proxy=localhost,127.0.0.1,::1,.ouo.chat,.bilivideo.com,.bilivideo.cn,.bilivideo.net
```

The shipped defaults include the resolver and Bilibili domains used by the
original workaround. `.example.com` covers the domain and its subdomains in the
intended Python/yt-dlp proxy selector. Do not copy Windows-style `*.example.com`
patterns or complete URLs into this list. A missing default INI uses built-in
defaults; an explicitly selected missing INI is an error. Settings are saved only
when the Save button is used.

Commands for a terminal or script:

```text
VRCVideoProxy.exe --version
VRCVideoProxy.exe --check-config
VRCVideoProxy.exe --print-steam-option
VRCVideoProxy.exe --config "D:\Settings\vrc.ini" --print-steam-option
VRCVideoProxy.exe --no-ui -- "D:\SteamLibrary\steamapps\common\VRChat\launch.exe" --no-vr
```

Because `VRCVideoProxy.exe` is a Windows GUI subsystem executable (to avoid flashing a
console window on Steam launch), interactive shells return to the prompt immediately
unless output is piped or waited on (for example `VRCVideoProxy.exe --check-config | Out-Host`
in PowerShell or `start /wait "" ...` in cmd).

The last command is an advanced manual invocation. Normal use keeps Steam's
`%command%` so Steam supplies its own launcher and mode-specific arguments.
Arguments after the original executable are always forwarded to it, including
names that happen to match wrapper options.

## VRCVideoCacher compatibility

The launcher can also wrap an independently started VRCVideoCacher process. Both
VRChat and Cacher must receive the intended environment; changing VRChat's launch
options does not change a Cacher process started by VRCX, Steam or the desktop.

Version 0.1.1 adds the local playback alias `localhost.youtube.com` to the defaults.
For an existing INI, use **添加 Cacher 直连域名** (Add Cacher direct hosts), then Save.
This preserves a custom proxy port and the rest of the direct-domain list.

For Steam installations, use the same `"full-path\\VRCVideoProxy.exe" %command%`
prefix in the launch options of **both** applications. Start Cacher before VRChat.
An already running Cacher must be exited and relaunched for the new environment
to apply. See [the compatibility guide](docs/VRCVideoCacher.md) for standalone
installations, local playback domains, TUN and testing limitations.

Cacher continues handling its own cache, cookies and video extraction. This
project does not bundle, install or patch Cacher, and does not read its account data.

## Build and test

Requirements: Windows 10/11 x64, CMake 3.20+, and either Visual Studio C++ Build Tools
or MinGW-w64 with C++17 support. No third-party application libraries are fetched.

MSVC, from a Developer Command Prompt:

```bat
cmake -S . -B build -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cpack --config build\CPackConfig.cmake -C Release
```

MinGW-w64, with `g++`, `windres` and `mingw32-make` on PATH:

```bat
cmake -S . -B build-mingw -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-mingw --parallel
ctest --test-dir build-mingw --output-on-failure
cpack --config build-mingw\CPackConfig.cmake
```

Packages are written to the selected build folder's `dist` directory. Both
toolchains statically link their C++ runtime; distribution packages require only
Windows system DLLs. Binaries are currently unsigned.

Tests exercise real processes and descendants, not a live game. They check Unicode
and space-containing paths, empty/quoted/special arguments, config validation,
case-insensitive environment overrides, parent isolation, working directory and
exit-code propagation. Verify both video services in-game before adopting a new
release; game-specific launchers can choose how to propagate their environment.

## Packaging and releases

The single source of truth for the version is `project(VRCVideoProxy VERSION ...)` in
`CMakeLists.txt`; CMake generates `resources.rc` and `app.manifest` during configure.
Build locally with MSVC or MinGW-w64, run `ctest`, package with `cpack`, and compute a
checksum before uploading a release ZIP (for example `Get-FileHash -Algorithm SHA256`
in PowerShell or `certutil -hashfile <zip> SHA256`).

See [CONTRIBUTING.md](CONTRIBUTING.md) for local build and publishing steps.

## Background

On one tested Windows setup, letting VRChat's resolver discover Windows system
proxy settings was much slower than giving the same bundled resolver explicit
proxy environment variables. That observation motivated this wrapper; it does
not establish one universal cause or guarantee a particular speedup.

References: [VRChat video troubleshooting](https://help.vrchat.com/hc/en-us/articles/1500002378742-I-m-having-issues-with-video-players-in-VRChat),
[VRChat launch options](https://docs.vrchat.com/docs/launch-options),
[yt-dlp proxy selection](https://github.com/yt-dlp/yt-dlp/blob/2026.08.19/yt_dlp/utils/networking.py),
[Windows CreateProcessW](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-createprocessw).

MIT license. Independent community utility, not affiliated with VRChat or any
proxy/accelerator vendor.
