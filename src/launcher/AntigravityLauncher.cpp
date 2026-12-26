// Antigravity Auto-Shield Background Launcher
// Compiles with MSVC (cl /O2 AntigravityLauncher.cpp) or MinGW (g++ -O2 -mwindows AntigravityLauncher.cpp -o AntigravityLauncher.exe)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>

bool FileExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

bool DirExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY));
}

std::wstring GetExecutableDir() {
    wchar_t buffer[MAX_PATH];
    GetModuleFileNameW(NULL, buffer, MAX_PATH);
    std::wstring path(buffer);
    size_t pos = path.find_last_of(L"\\/");
    return (pos != std::string::npos) ? path.substr(0, pos) : L"";
}

std::wstring QuoteWindowsArg(const std::wstring& arg) {
    if (arg.empty()) return L"\"\"";
    if (arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;

    std::wstring result = L"\"";
    size_t backslashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            backslashes++;
        } else if (ch == L'"') {
            result.append(backslashes * 2 + 1, L'\\');
            result.push_back(L'"');
            backslashes = 0;
        } else {
            if (backslashes > 0) {
                result.append(backslashes, L'\\');
                backslashes = 0;
            }
            result.push_back(ch);
        }
    }
    if (backslashes > 0) {
        result.append(backslashes * 2, L'\\');
    }
    result.push_back(L'"');
    return result;
}

bool IsAlreadyPatched(const std::wstring& patchBat) {
    SECURITY_ATTRIBUTES sa = { sizeof(SECURITY_ATTRIBUTES), NULL, TRUE };
    HANDLE hRead = NULL, hWrite = NULL;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return false;
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = { sizeof(STARTUPINFOW) };
    PROCESS_INFORMATION pi = {};
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWrite;
    si.hStdError = NULL;
    si.hStdInput = NULL;

    std::wstring cmd = L"\"" + patchBat + L"\" --check-only";
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(0);

    BOOL started = CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(hWrite);

    std::string output;
    if (started) {
        DWORD waitRes = WaitForSingleObject(pi.hProcess, 5000);
        if (waitRes == WAIT_OBJECT_0) {
            char buf[64];
            DWORD read = 0;
            while (ReadFile(hRead, buf, sizeof(buf) - 1, &read, NULL) && read > 0) {
                buf[read] = '\0';
                output += buf;
            }
        } else {
            TerminateProcess(pi.hProcess, 1);
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(hRead);

    return output.find('1') != std::string::npos;
}

void TriggerSilentPatch(const std::wstring& appDir) {
    // Look for persistent patcher in resources\rtl-patch or %APPDATA%\Antigravity\rtl-patch
    std::wstring patchBat = appDir + L"\\resources\\rtl-patch\\patch.bat";
    if (!FileExists(patchBat)) {
        wchar_t appData[MAX_PATH];
        if (GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH) > 0) {
            patchBat = std::wstring(appData) + L"\\Antigravity\\rtl-patch\\patch.bat";
        }
    }

    if (!FileExists(patchBat)) return;

    // Skip rebuilding app.asar on normal launches when already patched
    if (IsAlreadyPatched(patchBat)) return;

    // Run patch synchronously (bounded timeout) to avoid racing with Antigravity.exe opening app.asar
    std::wstring cmd = L"\"" + patchBat + L"\" --no-kill";
    STARTUPINFOW si = { sizeof(STARTUPINFOW) };
    PROCESS_INFORMATION pi = {};
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(0);

    if (CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 15000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    std::wstring appDir = GetExecutableDir();
    std::wstring realExe = appDir + L"\\Antigravity.exe";

    if (!FileExists(realExe)) {
        MessageBoxW(NULL, 
            L"Could not locate original Antigravity.exe in the installation directory.",
            L"Antigravity Launcher Error", MB_ICONERROR | MB_OK);
        return 1;
    }

    // Trigger update-healing check before starting Antigravity.exe
    TriggerSilentPatch(appDir);

    // Forward command line arguments directly to Antigravity.exe
    LPWSTR fullCmdLine = GetCommandLineW();
    STARTUPINFOW si = { sizeof(STARTUPINFOW) };
    PROCESS_INFORMATION pi = {};
    GetStartupInfoW(&si);

    std::wstring targetCmd = QuoteWindowsArg(realExe);
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(fullCmdLine, &argc);
    if (argv && argc > 1) {
        for (int i = 1; i < argc; ++i) {
            targetCmd += L" ";
            targetCmd += QuoteWindowsArg(argv[i]);
        }
        LocalFree(argv);
    }

    std::vector<wchar_t> cmdBuf(targetCmd.begin(), targetCmd.end());
    cmdBuf.push_back(0);

    if (CreateProcessW(realExe.c_str(), cmdBuf.data(), NULL, NULL, FALSE, 0, NULL, appDir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    } else {
        MessageBoxW(NULL, L"Failed to start Antigravity.exe.", L"Antigravity Launcher Error", MB_ICONERROR | MB_OK);
        return 1;
    }
}
