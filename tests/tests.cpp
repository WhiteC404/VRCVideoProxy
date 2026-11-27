#include "core.hpp"
#include <shellapi.h>
#include <functional>
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool passed, const char* message) { if (!passed) throw std::runtime_error(message); }
void Throws(const std::function<void()>& action, const char* message) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
std::wstring Env(const wchar_t* key) {
    const DWORD size = GetEnvironmentVariableW(key, nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    value.resize(GetEnvironmentVariableW(key, value.data(), size));
    return value;
}
void WriteRaw(const std::wstring& path, const std::string& bytes) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(file != INVALID_HANDLE_VALUE, "Cannot create raw test file");
    DWORD written = 0;
    const BOOL ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(file);
    Check(ok && written == bytes.size(), "Cannot write raw test file");
}
struct CaptureResult {
    DWORD code = 0;
    std::string stdoutText;
    std::string stderrText;
};
CaptureResult RunCapture(const std::wstring& executable, const std::vector<std::wstring>& args) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE outRead = nullptr, outWrite = nullptr, errRead = nullptr, errWrite = nullptr;
    Check(CreatePipe(&outRead, &outWrite, &sa, 0) != 0, "CreatePipe stdout failed");
    Check(CreatePipe(&errRead, &errWrite, &sa, 0) != 0, "CreatePipe stderr failed");
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);
    auto command = vrcvp::CommandLine(executable, args);
    STARTUPINFOW start{};
    start.cb = sizeof(start);
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdOutput = outWrite;
    start.hStdError = errWrite;
    start.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE, 0,
        nullptr, vrcvp::Directory(executable).c_str(), &start, &process);
    CloseHandle(outWrite);
    CloseHandle(errWrite);
    if (!started) {
        CloseHandle(outRead);
        CloseHandle(errRead);
        throw std::runtime_error("RunCapture CreateProcessW failed");
    }
    CloseHandle(process.hThread);
    auto drain = [](HANDLE pipe) {
        std::string data;
        char buffer[1024];
        DWORD count = 0;
        while (ReadFile(pipe, buffer, sizeof(buffer), &count, nullptr) && count > 0) data.append(buffer, count);
        return data;
    };
    CaptureResult result;
    result.stdoutText = drain(outRead);
    result.stderrText = drain(errRead);
    CloseHandle(outRead);
    CloseHandle(errRead);
    WaitForSingleObject(process.hProcess, INFINITE);
    GetExitCodeProcess(process.hProcess, &result.code);
    CloseHandle(process.hProcess);
    return result;
}
struct Temp {
    std::wstring path;
    std::vector<std::wstring> files;
    Temp() {
        wchar_t root[MAX_PATH + 1]{};
        Check(GetTempPathW(MAX_PATH, root) > 0, "GetTempPath failed");
        path = std::wstring(root) + L"VRCVP test 中文 " + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
        Check(CreateDirectoryW(path.c_str(), nullptr) != 0, "Cannot create isolated test directory");
    }
    std::wstring File(const std::wstring& name) { files.push_back(path + L"\\" + name); return files.back(); }
    ~Temp() {
        // Only explicitly tracked files and this newly created, empty directory.
        for (const auto& file : files) DeleteFileW(file.c_str());
        RemoveDirectoryW(path.c_str());
    }
};
vrcvp::Environment Decode(const std::vector<wchar_t>& block) {
    vrcvp::Environment result;
    for (const wchar_t* p = block.data(); *p; p += wcslen(p) + 1) {
        const std::wstring value(p);
        const auto equal = value.find(L'=', value[0] == L'=' ? 1 : 0);
        result[value.substr(0, equal)] = value.substr(equal + 1);
    }
    return result;
}
std::vector<std::wstring> DecodeKeys(const std::vector<wchar_t>& block) {
    std::vector<std::wstring> keys;
    for (const wchar_t* p = block.data(); *p; p += wcslen(p) + 1) {
        const std::wstring value(p);
        const auto equal = value.find(L'=', value[0] == L'=' ? 1 : 0);
        keys.push_back(value.substr(0, equal));
    }
    return keys;
}
void Quoting() {
    const std::vector<std::wstring> values{L"", L"normal", L"white space", L"\t", L"\\", L"C:\\with space\\", L"one\"two", L"\\\"", L"中文✓", L"a&b|c>file;$(text)"};
    for (const auto& value : values) {
        const auto line = vrcvp::CommandLine(L"C:\\test path\\app.exe", {value, L"--tail"});
        int count = 0;
        auto* decoded = CommandLineToArgvW(line.c_str(), &count);
        const bool correct = decoded && count == 3 && decoded[1] == value && std::wstring(decoded[2]) == L"--tail";
        if (decoded) LocalFree(decoded);
        Check(correct, "Argument quoting round trip failed");
    }
}
void ConfigAndEnvironment(Temp& temp, const std::wstring& shippedIni) {
    vrcvp::Config config;
    vrcvp::Validate(config);
    Check(config.proxy == L"http://127.0.0.1:7890", "Default proxy changed");
    Check(config.noProxy.find(L"localhost.youtube.com") != std::wstring::npos, "Default Cacher playback alias is missing");
    if (!shippedIni.empty()) {
        const auto shipped = vrcvp::ReadConfig(shippedIni);
        Check(shipped.proxy == config.proxy && shipped.noProxy == config.noProxy, "Shipped config/VRCVideoProxy.ini does not match built-in defaults");
    }
    vrcvp::Config migrated{L"http://127.0.0.1:17890", L"LOCALHOST,.example.com"};
    vrcvp::EnableCacherCompatibility(migrated);
    Check(migrated.proxy == L"http://127.0.0.1:17890" && migrated.noProxy.find(L".example.com") != std::wstring::npos, "Cacher migration overwrote user settings");
    Check(migrated.noProxy == L"LOCALHOST,.example.com,127.0.0.1,::1,[::1],localhost.youtube.com", "Cacher migration failed to retain local hosts without duplicates");
    const auto migratedOnce = migrated.noProxy;
    vrcvp::EnableCacherCompatibility(migrated);
    Check(migrated.noProxy == migratedOnce, "Cacher migration is not idempotent");
    Check(vrcvp::NormalizeNoProxy(L"localhost\r\n .bilivideo.com, ::1") == L"localhost,.bilivideo.com,::1,[::1]", "Domain normalization failed");
    Check(vrcvp::NormalizeNoProxy(L"[::1]") == L"[::1],::1", "Bracketed loopback alias missing");
    Check(vrcvp::NormalizeNoProxy(L"::1,[::1]") == L"::1,[::1]", "Loopback aliases duplicated");
    Check(vrcvp::NormalizeNoProxy(L"").empty(), "Empty direct list changed");
    Check(vrcvp::NormalizeNoProxy(L"*") == L"*", "Wildcard-all no_proxy rejected");
    Throws([] { vrcvp::NormalizeNoProxy(L"https://example.com/"); }, "URL accepted as a domain");
    Throws([] { vrcvp::NormalizeNoProxy(L"*.example.com"); }, "Unsupported wildcard accepted");
    Throws([] { vrcvp::NormalizeNoProxy(L"..."); }, "Dot-only hostname accepted");
    Throws([] { vrcvp::NormalizeNoProxy(L"---"); }, "Dash-only hostname accepted");
    Throws([] { vrcvp::NormalizeNoProxy(L"[[1]"); }, "Mismatched IPv6 bracket accepted");
    Throws([] { vrcvp::Config c; c.proxy = L"http://localhost:0"; vrcvp::Validate(c); }, "Port zero accepted");
    Throws([] { vrcvp::Config c; c.proxy = L"http://127.0.0.1:"; vrcvp::Validate(c); }, "Empty port accepted");
    Throws([] { vrcvp::Config c; c.proxy = L"http://127.0.0.1:/"; vrcvp::Validate(c); }, "Empty port with slash accepted");
    Throws([] { vrcvp::Config c; c.proxy = L"http://[::1]:"; vrcvp::Validate(c); }, "IPv6 empty port accepted");
    Throws([] { vrcvp::Config c; c.proxy = L"http://127.0.0.1:7890\x0b"; vrcvp::Validate(c); }, "Control character accepted");
    Throws([] { vrcvp::Config c; c.proxy = L"https://localhost:7890"; vrcvp::Validate(c); }, "Unsupported proxy scheme accepted");
    Throws([] { vrcvp::Config c; c.proxy = L"http://user:password@localhost:7890"; vrcvp::Validate(c); }, "Credentials accepted");
    Throws([] { vrcvp::Config c; c.proxy = L"http://localhost:7890/path"; vrcvp::Validate(c); }, "Proxy path accepted");
    {
        vrcvp::Config normalized{L"HTTP://127.0.0.1:7890/", L"localhost"};
        vrcvp::Validate(normalized);
        Check(normalized.proxy == L"http://127.0.0.1:7890", "Scheme lowercase or trailing slash normalization failed");
    }
    // Lossy conversions must never throw even on invalid byte/UTF-16 sequences.
    Check(!vrcvp::WideLossy("\xFF\xFE" "bad").empty(), "WideLossy failed on invalid UTF-8");
    Check(!vrcvp::Utf8Lossy(std::wstring(1, static_cast<wchar_t>(0xD800)) + L"ok").empty(), "Utf8Lossy failed on lone surrogate");
    // ReadConfig edge cases: BOM, invalid UTF-8, duplicate key, unknown key, syntax error, >64 KiB, missing default.
    {
        const auto missing = vrcvp::ReadConfig(temp.path + L"\\does_not_exist.ini");
        Check(missing.proxy == vrcvp::Config{}.proxy, "Missing config did not return defaults");
        const auto bomPath = temp.File(L"bom.ini");
        WriteRaw(bomPath, "\xEF\xBB\xBFproxy_url=http://127.0.0.1:8888\r\nno_proxy=localhost\r\n");
        const auto bomCfg = vrcvp::ReadConfig(bomPath);
        Check(bomCfg.proxy == L"http://127.0.0.1:8888" && bomCfg.noProxy == L"localhost", "UTF-8 BOM config failed");
        const auto badUtf8 = temp.File(L"bad_utf8.ini");
        WriteRaw(badUtf8, "proxy_url=http://127.0.0.1:7890\n# \xFF\xFE\n");
        Throws([&] { vrcvp::ReadConfig(badUtf8); }, "Invalid UTF-8 config accepted");
        const auto dupKey = temp.File(L"dup.ini");
        WriteRaw(dupKey, "proxy_url=http://127.0.0.1:7890\nproxy_url=http://127.0.0.1:7891\n");
        Throws([&] { vrcvp::ReadConfig(dupKey); }, "Duplicate key accepted");
        const auto unknownKey = temp.File(L"unknown.ini");
        WriteRaw(unknownKey, "proxy_url=http://127.0.0.1:7890\nextra=1\n");
        Throws([&] { vrcvp::ReadConfig(unknownKey); }, "Unknown key accepted");
        const auto noEqual = temp.File(L"no_equal.ini");
        WriteRaw(noEqual, "[section]\nproxy_url=http://127.0.0.1:7890\n");
        Throws([&] { vrcvp::ReadConfig(noEqual); }, "Line without '=' accepted");
        const auto oversized = temp.File(L"oversized.ini");
        WriteRaw(oversized, std::string(70000, '#'));
        Throws([&] { vrcvp::ReadConfig(oversized); }, "Oversized config accepted");
    }
    const auto path = temp.File(L"设置 with space.ini");
    vrcvp::WriteConfig(path, config);
    config.proxy = L"http://[::1]:17890";
    config.noProxy = L"localhost,.bilivideo.com";
    vrcvp::WriteConfig(path, config);
    const auto decoded = vrcvp::ReadConfig(path);
    Check(decoded.proxy == config.proxy && decoded.noProxy == config.noProxy, "Atomic config round trip failed");
    vrcvp::Environment original{{L"https_proxy",L"old"},{L"HTTP_PROXY",L"old"},{L"NO_PROXY",L"old"},{L"=C:",L"C:\\drive cwd"},{L"KEEP",L"中文"}};
    const auto originalCopy = original;
    const auto block = vrcvp::ChildEnvironment(original, config);
    Check(block.size() >= 2 && block.back() == 0 && block[block.size() - 2] == 0, "Environment is not double terminated");
    const auto child = Decode(block);
    const auto keys = DecodeKeys(block);
    Check(child.at(L"HTTPS_PROXY") == config.proxy && child.at(L"http_proxy") == config.proxy, "Case-insensitive proxy replacement failed");
    Check(std::find(keys.begin(), keys.end(), L"HTTPS_PROXY") != keys.end(), "Canonical uppercase HTTPS_PROXY key was not emitted");
    Check(std::find(keys.begin(), keys.end(), L"https_proxy") == keys.end(), "Stale lowercase https_proxy key remained");
    Check(child.at(L"KEEP") == L"中文" && child.at(L"=C:") == L"C:\\drive cwd", "Inherited variables were lost");
    Check(child.size() == original.size() + 1, "Duplicate proxy environment keys");
    Check(original == originalCopy, "Parent environment was changed");
}
void Parsing() {
    Check(vrcvp::Directory(L"C:\\launcher.exe") == L"C:\\", "Drive-root working directory is not absolute");
    Check(vrcvp::Directory(L"\\\\?\\C:\\launcher.exe") == L"\\\\?\\C:\\", "Extended-length drive-root working directory is not absolute");
    Check(vrcvp::HasNoUiOption({L"--no-ui", L"launcher.exe"}), "Wrapper --no-ui not detected");
    Check(!vrcvp::HasNoUiOption({L"launcher.exe", L"--no-ui"}), "Child --no-ui was misclassified as wrapper option");
    Check(!vrcvp::HasNoUiOption({L"--", L"launcher.exe", L"--no-ui"}), "Post-separator --no-ui was misclassified as wrapper option");
    Check(!vrcvp::HasNoUiOption({L"--config", L"--no-ui", L"launcher.exe"}), "--config value was misclassified as --no-ui");
    Check(vrcvp::HasNoUiOption({L"--unknown", L"--no-ui"}), "--no-ui after unknown wrapper flag not detected");
    const auto options = vrcvp::ParseOptions({L"--no-ui",L"launcher.exe",L"--version",L""}, L"settings.ini");
    Check(options.launcher == L"launcher.exe" && options.arguments == std::vector<std::wstring>{L"--version",L""}, "Child arguments were consumed as wrapper options");
    Check(vrcvp::ParseOptions({}, L"settings.ini").settings, "Double-click does not open settings");
    Throws([] { vrcvp::ParseOptions({L"--config"}, L"settings.ini"); }, "Missing configuration argument accepted");
    Throws([] { vrcvp::ParseOptions({L"--version",L"--settings"}, L"settings.ini"); }, "Conflicting actions accepted");
    Check(vrcvp::SteamOption(L"C:\\tool path\\VRCVideoProxy.exe", options) == L"\"C:\\tool path\\VRCVideoProxy.exe\" %command%", "Steam path is not quoted");
}
void Integration(Temp& temp, const std::wstring& launcherSource, const std::wstring& probeSource) {
    const auto launcher = temp.File(L"视频 Proxy launcher.exe");
    const auto probe = temp.File(L"child probe with spaces.exe");
    Check(CopyFileW(launcherSource.c_str(), launcher.c_str(), TRUE) != 0, "Cannot copy launcher into Unicode path");
    Check(CopyFileW(probeSource.c_str(), probe.c_str(), TRUE) != 0, "Cannot copy probe into Unicode path");
    vrcvp::Config config;
    config.proxy = L"http://127.0.0.1:17890";
    config.noProxy = L"localhost,.bilivideo.com";
    const auto path = temp.File(L"custom config 中文.ini");
    vrcvp::WriteConfig(path, config);
    // CLI output & contract checks
    {
        const auto ver = RunCapture(launcher, {L"--version"});
        Check(ver.code == 0 && ver.stdoutText.rfind("VRCVideoProxy ", 0) == 0, "--version CLI output failed");
        const auto help = RunCapture(launcher, {L"--help"});
        Check(help.code == 0 && help.stdoutText.find("--check-config") != std::string::npos, "--help CLI output failed");
        const auto check = RunCapture(launcher, {L"--no-ui", L"--config", path, L"--check-config"});
        Check(check.code == 0 && check.stdoutText.find("proxy_url=http://127.0.0.1:17890") != std::string::npos, "--check-config CLI output failed");
        const auto steam = RunCapture(launcher, {L"--config", path, L"--print-steam-option"});
        Check(steam.code == 0 && steam.stdoutText.find("%command%") != std::string::npos && steam.stdoutText.find("--config") != std::string::npos, "--print-steam-option CLI output failed");
        const auto selfLoop = RunCapture(launcher, {L"--no-ui", launcher});
        Check(selfLoop.code == 2 && selfLoop.stderrText.find("cannot launch itself") != std::string::npos, "Self-launch recursion was not blocked");
    }
    SetEnvironmentVariableW(L"https_proxy", L"parent-sentinel");
    SetEnvironmentVariableW(L"VRCVP_TEST_MARKER", L"keep-中文-✓");
    const auto environmentBefore = vrcvp::InheritedEnvironment();
    std::vector<std::wstring> args{L"--no-ui",L"--config",path,L"--",probe,L"--version",L"argument with spaces",L"",L"C:\\path with space\\",L"literal\"quote",L"参数✓",L"url?x=1&y=$(literal)%VALUE%"};
    // Outer launch supplies unrelated defaults; the actual wrapper must read
    // its custom file and replace only its own child's proxy environment.
    Check(vrcvp::Launch(launcher,args,vrcvp::Config{}) == 42, "Real process, CRT argv, working directory, environment or descendant inheritance failed");
    Check(vrcvp::InheritedEnvironment() == environmentBefore, "Launching modified the calling process environment");
    Check(vrcvp::Launch(launcher,{L"--no-ui",L"--config",temp.path + L"\\missing.ini",probe},config) == 2, "Missing custom config did not fail cleanly");
    Throws([&] { vrcvp::Launch(temp.path + L"\\missing.exe",{},config); }, "Missing executable accepted");
    Check(Env(L"https_proxy") == L"parent-sentinel", "Proxy value leaked into parent");
    vrcvp::EnableCacherCompatibility(config);
    vrcvp::WriteConfig(path, config);
    Check(vrcvp::Launch(launcher,{L"--no-ui",L"--config",path,probe,L"--cacher"},vrcvp::Config{}) == 43, "An independently launched Cacher did not receive the proxy and local playback bypass environment");
    Check(vrcvp::InheritedEnvironment() == environmentBefore, "Cacher launch changed the parent environment");
}
void ConsoleOutput(const std::wstring& launcher, const std::wstring& probe) {
    auto command = vrcvp::CommandLine(probe, {L"--console-host", launcher});
    STARTUPINFOW start{};
    start.cb = sizeof(start);
    start.dwFlags = STARTF_USESHOWWINDOW;
    start.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};
    Check(CreateProcessW(probe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr, &start, &process) != 0, "Cannot start isolated console test host");
    CloseHandle(process.hThread);
    const auto wait = WaitForSingleObject(process.hProcess, 15000);
    if (wait != WAIT_OBJECT_0) TerminateProcess(process.hProcess, 99);
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    Check(wait == WAIT_OBJECT_0 && code == 0, "Console output or redirection regression");
}
}
int wmain(int argc, wchar_t** argv) {
    try {
        Check(argc == 3 || argc == 4, "Expected launcher and probe executable paths (and optional shipped INI path)");
        Temp temp;
        const std::wstring shippedIni = argc == 4 ? std::wstring(argv[3]) : std::wstring();
        Quoting(); std::cout << "PASS Windows argument quoting\n";
        ConfigAndEnvironment(temp, shippedIni); std::cout << "PASS configuration, validation, error safety and isolated Unicode environment\n";
        Parsing(); std::cout << "PASS Steam option, --no-ui scoping and command-line parsing\n";
        Integration(temp, argv[1], argv[2]); std::cout << "PASS real child process, CLI output, self-launch guard, arguments, descendant environment, working directory, exit code and parent isolation\n";
        ConsoleOutput(argv[1], argv[2]); std::cout << "PASS parent-console stdout/stderr and redirected output\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
}
