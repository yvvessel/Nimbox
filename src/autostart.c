#include "autostart.h"
#include <windows.h>
#include <shellapi.h>
#include <wchar.h>
#include <wctype.h>

#define AUTOSTART_RUN_KEY   L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define AUTOSTART_VALUE_NAME L"Nimbox"
#define AUTOSTART_ARG       L"--minimized"

bool autostart_command_has_minimized_arg(const wchar_t *cmd) {
    if (!cmd || cmd[0] == L'\0') return false;

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(cmd, &argc);
    bool found = false;
    if (argv) {
        for (int i = 1; i < argc; i++) {
            if (_wcsicmp(argv[i], AUTOSTART_ARG) == 0) {
                found = true;
                break;
            }
        }
        LocalFree(argv);
    }
    return found;
}

static void trim_whitespace(wchar_t *str) {
    if (!str) return;
    wchar_t *start = str;
    while (*start && iswspace(*start)) start++;
    if (start != str) {
        wmemmove(str, start, wcslen(start) + 1);
    }
    size_t len = wcslen(str);
    while (len > 0 && iswspace(str[len - 1])) {
        str[--len] = L'\0';
    }
}

bool autostart_ensure_minimized_in_key(const wchar_t *subkey) {
    if (!subkey) return false;

    wchar_t existing_cmd[MAX_PATH + 128] = {0};
    if (!autostart_read_command_in_key(subkey, existing_cmd, MAX_PATH + 128)) {
        return true; // Autostart desativado: preserva como esta
    }

    if (autostart_command_has_minimized_arg(existing_cmd)) {
        return true; // Ja possui --minimized: nao reescreve o Registro
    }

    wchar_t current_exe[MAX_PATH] = {0};
    DWORD exe_len = GetModuleFileNameW(NULL, current_exe, MAX_PATH);
    if (exe_len == 0 || exe_len >= MAX_PATH) {
        return false;
    }

    trim_whitespace(existing_cmd);

    bool matches_bare_path = (_wcsicmp(existing_cmd, current_exe) == 0);
    bool matches_argv0 = false;

    if (!matches_bare_path) {
        int argc = 0;
        LPWSTR *argv = CommandLineToArgvW(existing_cmd, &argc);
        if (argv) {
            if (argc >= 1 && _wcsicmp(argv[0], current_exe) == 0) {
                matches_argv0 = true;
            }
            LocalFree(argv);
        }
    }

    if (!matches_bare_path && !matches_argv0) {
        return true; // Entrada aponta para outro executavel: nao altera
    }

    wchar_t updated_cmd[MAX_PATH + 160] = {0};
    int written = 0;
    if (matches_bare_path) {
        written = swprintf(updated_cmd, MAX_PATH + 160, L"\"%ls\" %ls", current_exe, AUTOSTART_ARG);
    } else {
        written = swprintf(updated_cmd, MAX_PATH + 160, L"%ls %ls", existing_cmd, AUTOSTART_ARG);
    }
    if (written <= 0 || written >= (int)(MAX_PATH + 160)) {
        return false;
    }

    HKEY hKey = NULL;
    LONG res = RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_SET_VALUE, &hKey);
    if (res != ERROR_SUCCESS) {
        return false;
    }

    DWORD data_bytes = (DWORD)((wcslen(updated_cmd) + 1) * sizeof(wchar_t));
    res = RegSetValueExW(hKey, AUTOSTART_VALUE_NAME, 0, REG_SZ, (const BYTE *)updated_cmd, data_bytes);
    RegCloseKey(hKey);
    return (res == ERROR_SUCCESS);
}

bool autostart_build_command(wchar_t *out_cmd, size_t max_chars) {
    if (!out_cmd || max_chars < 16) return false;

    wchar_t exe_path[MAX_PATH] = {0};
    DWORD len = GetModuleFileNameW(NULL, exe_path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return false;
    }

    int written = swprintf(out_cmd, max_chars, L"\"%ls\" %ls", exe_path, AUTOSTART_ARG);
    return (written > 0 && (size_t)written < max_chars);
}

bool autostart_read_command_in_key(const wchar_t *subkey, wchar_t *out_cmd, size_t max_chars) {
    if (!subkey || !out_cmd || max_chars == 0) return false;
    out_cmd[0] = L'\0';

    HKEY hKey = NULL;
    LONG res = RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_QUERY_VALUE, &hKey);
    if (res != ERROR_SUCCESS) {
        return false;
    }

    DWORD type = 0;
    DWORD byte_size = (DWORD)(max_chars * sizeof(wchar_t));
    res = RegQueryValueExW(hKey, AUTOSTART_VALUE_NAME, NULL, &type, (LPBYTE)out_cmd, &byte_size);
    RegCloseKey(hKey);

    if (res != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) {
        out_cmd[0] = L'\0';
        return false;
    }

    out_cmd[max_chars - 1] = L'\0';
    return (out_cmd[0] != L'\0');
}

bool autostart_is_enabled_in_key(const wchar_t *subkey) {
    wchar_t cmd[MAX_PATH + 32];
    return autostart_read_command_in_key(subkey, cmd, MAX_PATH + 32);
}

bool autostart_set_enabled_in_key(const wchar_t *subkey, bool enable) {
    if (!subkey) return false;

    if (enable) {
        wchar_t cmd[MAX_PATH + 32];
        if (!autostart_build_command(cmd, MAX_PATH + 32)) {
            return false;
        }

        HKEY hKey = NULL;
        LONG res = RegCreateKeyExW(
            HKEY_CURRENT_USER,
            subkey,
            0,
            NULL,
            REG_OPTION_NON_VOLATILE,
            KEY_SET_VALUE,
            NULL,
            &hKey,
            NULL
        );
        if (res != ERROR_SUCCESS) {
            return false;
        }

        DWORD data_bytes = (DWORD)((wcslen(cmd) + 1) * sizeof(wchar_t));
        res = RegSetValueExW(hKey, AUTOSTART_VALUE_NAME, 0, REG_SZ, (const BYTE *)cmd, data_bytes);
        RegCloseKey(hKey);
        return (res == ERROR_SUCCESS);
    } else {
        HKEY hKey = NULL;
        LONG res = RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_SET_VALUE, &hKey);
        if (res == ERROR_FILE_NOT_FOUND) {
            return true; // Chave nao existe, logo ja esta desativado
        }
        if (res != ERROR_SUCCESS) {
            return false;
        }

        res = RegDeleteValueW(hKey, AUTOSTART_VALUE_NAME);
        RegCloseKey(hKey);
        return (res == ERROR_SUCCESS || res == ERROR_FILE_NOT_FOUND);
    }
}

bool autostart_is_enabled(void) {
    return autostart_is_enabled_in_key(AUTOSTART_RUN_KEY);
}

bool autostart_set_enabled(bool enable) {
    return autostart_set_enabled_in_key(AUTOSTART_RUN_KEY, enable);
}

bool autostart_ensure_minimized(void) {
    return autostart_ensure_minimized_in_key(AUTOSTART_RUN_KEY);
}
