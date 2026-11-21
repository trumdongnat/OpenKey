/*----------------------------------------------------------
OpenKey - The Cross platform Open source Vietnamese Keyboard application.

Copyright (C) 2019 Mai Vu Tuyen
Contact: maivutuyen.91@gmail.com
Github: https://github.com/tuyenvm/OpenKey
Fanpage: https://www.facebook.com/OpenKeyVN

This file is belong to the OpenKey project, Win32 version
which is released under GPL license.
You can fork, modify, improve this program. If you
redistribute your new version, it MUST be open source.
-----------------------------------------------------------*/
#include "BlacklistDialog.h"
#include "AppDelegate.h"
#include "OpenKeyHelper.h"
#include <tlhelp32.h>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <commdlg.h>
#include <string>
#include <vector>

//<cctype> functions are undefined for negative char values (UTF-8 bytes)
static bool isSpaceChar(char c) { return isspace((unsigned char)c) != 0; }
static char toUpperChar(char c) { return (char)toupper((unsigned char)c); }


using namespace std;

set<string> BlacklistDialog::s_blacklistApps;
BlacklistDialog* BlacklistDialog::s_instance = nullptr;

// Helper structure for EnumWindows callback
struct ProcessWindowInfo {
    DWORD processId;
    bool hasVisibleWindow;
};

// Callback function to check if a process has visible windows
BOOL CALLBACK CheckProcessWindowsProc(HWND hwnd, LPARAM lParam) {
    ProcessWindowInfo* pInfo = reinterpret_cast<ProcessWindowInfo*>(lParam);
    
    DWORD windowProcessId;
    GetWindowThreadProcessId(hwnd, &windowProcessId);
    
    if (windowProcessId == pInfo->processId && IsWindowVisible(hwnd)) {
        // Check if it's a real window (not just a hidden system window)
        LONG style = GetWindowLong(hwnd, GWL_STYLE);
        if (style & WS_VISIBLE) {
            // Additional check: window should have a title or be a main window
            TCHAR windowTitle[256];
            GetWindowText(hwnd, windowTitle, 256);
            
            // Check if it's a top-level window with some visible characteristics
            if (GetParent(hwnd) == NULL && (wcslen(windowTitle) > 0 || (style & WS_OVERLAPPEDWINDOW))) {
                pInfo->hasVisibleWindow = true;
                return FALSE; // Stop enumeration, we found a visible window
            }
        }
    }
    
    return TRUE; // Continue enumeration
}

// Helper function to check if a process has GUI windows
bool BlacklistDialog::hasGUIWindows(DWORD processId) {
    ProcessWindowInfo info;
    info.processId = processId;
    info.hasVisibleWindow = false;
    
    EnumWindows(CheckProcessWindowsProc, reinterpret_cast<LPARAM>(&info));
    
    return info.hasVisibleWindow;
}

BlacklistDialog::BlacklistDialog(const HINSTANCE& hInstance, const int& resourceId)
    : BaseDialog(hInstance, resourceId), isSelectingWindow(false), originalCursor(nullptr), hOverlayWindow(nullptr) {
    s_instance = this;
}

BlacklistDialog::~BlacklistDialog() {
    s_instance = nullptr;
}

void BlacklistDialog::initDialog() {
    SET_DIALOG_ICON(IDI_APP_ICON);
    
    hComboRunningApps = GetDlgItem(hDlg, IDC_COMBO_RUNNING_APPS);
    hButtonBrowse = GetDlgItem(hDlg, IDC_BUTTON_BROWSE_APP);
    hButtonSelectApp = GetDlgItem(hDlg, IDC_BUTTON_SELECT_APP);
    hListBlacklist = GetDlgItem(hDlg, IDC_LIST_BLACKLIST_APPS);
    hButtonAdd = GetDlgItem(hDlg, IDC_BUTTON_BLACKLIST_ADD);
    hButtonRemove = GetDlgItem(hDlg, IDC_BUTTON_BLACKLIST_REMOVE);
    hButtonClose = GetDlgItem(hDlg, IDC_BUTTON_BLACKLIST_CLOSE);
    
    // Initialize list view
    ListView_SetExtendedListViewStyle(hListBlacklist, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    
    LVCOLUMN lvc = {0};
    lvc.mask = LVCF_TEXT | LVCF_WIDTH;
    lvc.cx = 250;
    lvc.pszText = (LPWSTR)L"Application Name";
    ListView_InsertColumn(hListBlacklist, 0, &lvc);
    
    loadBlacklistFromFile();
    populateRunningApps();
    fillData();
}

void BlacklistDialog::fillData() {
    populateBlacklistView();
}

void BlacklistDialog::loadBlacklistFromFile() {
    blacklistApps.clear();
    ifstream file(getBlacklistFilePath().c_str());
    if (file.is_open()) {
        string line;
        while (getline(file, line)) {
            // Remove whitespace and convert to uppercase
            line.erase(remove_if(line.begin(), line.end(), isSpaceChar), line.end());
            if (!line.empty()) {
                transform(line.begin(), line.end(), line.begin(), toUpperChar);
                blacklistApps.insert(line);
            }
        }
        file.close();
    }
    
    // Update static variable
    s_blacklistApps = blacklistApps;
}

void BlacklistDialog::saveBlacklistToFile() {
    ofstream file(getBlacklistFilePath().c_str());
    if (file.is_open()) {
        for (const string& app : blacklistApps) {
            file << app << endl;
        }
        file.close();
    }
    
    // Update static variable
    s_blacklistApps = blacklistApps;
}

//blacklist.txt next to the executable. Kept as a wide string: a UTF-8 narrow
//path passed to fstream is read as the ANSI code page by MSVC, so it fails when
//the install folder contains Vietnamese (non-ASCII) characters.
static wstring blacklistFilePath() {
    TCHAR exePath[MAX_PATH];
    GetModuleFileName(NULL, exePath, MAX_PATH);
    wstring pathStr = exePath;
    size_t lastSlash = pathStr.find_last_of(L'\\');
    if (lastSlash != wstring::npos) {
        pathStr = pathStr.substr(0, lastSlash + 1);
    }
    return pathStr + L"blacklist.txt";
}

wstring BlacklistDialog::getBlacklistFilePath() {
    return blacklistFilePath();
}

//full path of a process' exe, empty if it can't be queried
static wstring getProcessImagePath(DWORD processId) {
    wstring result;
    HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (hProcess) {
        WCHAR path[MAX_PATH * 2];
        DWORD size = (DWORD)(sizeof(path) / sizeof(WCHAR));
        if (QueryFullProcessImageNameW(hProcess, 0, path, &size))
            result.assign(path, size);
        CloseHandle(hProcess);
    }
    return result;
}

//read a string from the exe's version resource ("FileDescription", "ProductName", ...)
static wstring getVersionString(const vector<BYTE>& versionData, LPCWSTR name) {
    struct LangCodePage { WORD language; WORD codePage; } *translations = NULL;
    UINT translationsSize = 0;
    vector<wstring> subBlocks;
    WCHAR subBlock[64];
    if (VerQueryValueW(versionData.data(), L"\\VarFileInfo\\Translation", (LPVOID*)&translations, &translationsSize)) {
        for (UINT i = 0; i < translationsSize / sizeof(LangCodePage); i++) {
            swprintf_s(subBlock, L"\\StringFileInfo\\%04x%04x\\%s", translations[i].language, translations[i].codePage, name);
            subBlocks.push_back(subBlock);
        }
    }
    //common fallbacks: English (US) Unicode / Western
    swprintf_s(subBlock, L"\\StringFileInfo\\040904b0\\%s", name);
    subBlocks.push_back(subBlock);
    swprintf_s(subBlock, L"\\StringFileInfo\\040904e4\\%s", name);
    subBlocks.push_back(subBlock);

    for (const wstring& block : subBlocks) {
        LPWSTR value = NULL;
        UINT valueSize = 0;
        if (VerQueryValueW(versionData.data(), block.c_str(), (LPVOID*)&value, &valueSize) && value && valueSize > 1) {
            wstring text(value);
            //trim spaces
            size_t first = text.find_first_not_of(L" \t");
            size_t last = text.find_last_not_of(L" \t");
            if (first != wstring::npos)
                return text.substr(first, last - first + 1);
        }
    }
    return wstring();
}

//"App name (file.exe)", or just "file.exe" when the exe has no description
static wstring describeApp(const wstring& fullPath, const wstring& exeName) {
    wstring appName;
    if (!fullPath.empty()) {
        DWORD dummy = 0;
        DWORD size = GetFileVersionInfoSizeW(fullPath.c_str(), &dummy);
        if (size > 0) {
            vector<BYTE> data(size);
            if (GetFileVersionInfoW(fullPath.c_str(), 0, size, data.data())) {
                appName = getVersionString(data, L"FileDescription");
                if (appName.empty())
                    appName = getVersionString(data, L"ProductName");
            }
        }
    }
    if (appName.empty() || _wcsicmp(appName.c_str(), exeName.c_str()) == 0)
        return exeName;
    return appName + L" (" + exeName + L")";
}

//"App name (file.exe)" -> "file.exe"; text without that form is returned as is
static wstring extractExeName(const wstring& text) {
    size_t close = text.find_last_not_of(L" \t");
    if (close != wstring::npos && text[close] == L')') {
        //find the matching "(" (the exe name itself may contain parentheses)
        int depth = 0;
        for (size_t i = close + 1; i-- > 0;) {
            if (text[i] == L')') depth++;
            else if (text[i] == L'(' && --depth == 0) {
                if (close > i + 1)
                    return text.substr(i + 1, close - i - 1);
                break;
            }
        }
    }
    size_t first = text.find_first_not_of(L" \t");
    size_t last = text.find_last_not_of(L" \t");
    return first == wstring::npos ? wstring() : text.substr(first, last - first + 1);
}

void BlacklistDialog::populateRunningApps() {
    runningApps.clear();
    SendMessage(hComboRunningApps, CB_RESETCONTENT, 0, 0);
    
    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnapshot == INVALID_HANDLE_VALUE) {
        return;
    }
    
    PROCESSENTRY32 pe32;
    pe32.dwSize = sizeof(PROCESSENTRY32);
    
    vector<wstring> displayItems;
    if (Process32First(hSnapshot, &pe32)) {
        set<string> uniqueApps;
        do {
            string exeName;
            // Convert wide string to regular string
            int size_needed = WideCharToMultiByte(CP_UTF8, 0, pe32.szExeFile, -1, NULL, 0, NULL, NULL);
            if (size_needed > 0) {
                exeName.resize(size_needed - 1);
                WideCharToMultiByte(CP_UTF8, 0, pe32.szExeFile, -1, &exeName[0], size_needed, NULL, NULL);
            }
            
            transform(exeName.begin(), exeName.end(), exeName.begin(), toUpperChar);
            
            // Filter out system processes and check for GUI windows
            if (uniqueApps.find(exeName) == uniqueApps.end() && 
                exeName != "SYSTEM" && 
                exeName != "EXPLORER.EXE" &&
                exeName != "WINLOGON.EXE" &&
                exeName != "CSRSS.EXE" &&
                exeName != "SMSS.EXE" &&
                exeName != "WININIT.EXE" &&
                exeName != "SERVICES.EXE" &&
                exeName != "LSASS.EXE" &&
                exeName != "SVCHOST.EXE" &&
                hasGUIWindows(pe32.th32ProcessID)) {
                
                uniqueApps.insert(exeName);
                runningApps.push_back(exeName);
                wstring display = describeApp(getProcessImagePath(pe32.th32ProcessID), pe32.szExeFile);
                displayItems.push_back(display);
                appDisplayNames[exeName] = display; //also used by the blacklist view
            }
        } while (Process32Next(hSnapshot, &pe32));
    }
    
    CloseHandle(hSnapshot);

    // Sort by the displayed text and add to combo box: "App name (file.exe)"
    sort(displayItems.begin(), displayItems.end(), [](const wstring& a, const wstring& b) {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    });
    for (const wstring& item : displayItems) {
        SendMessage(hComboRunningApps, CB_ADDSTRING, 0, (LPARAM)item.c_str());
    }
}

void BlacklistDialog::populateBlacklistView() {
    ListView_DeleteAllItems(hListBlacklist);
    
    int index = 0;
    for (const string& app : blacklistApps) {
        LVITEM lvi = {0};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = index++;
        lvi.iSubItem = 0;
        
        wstring wApp;
        int size_needed = MultiByteToWideChar(CP_UTF8, 0, app.c_str(), -1, NULL, 0);
        if (size_needed > 0) {
            wApp.resize(size_needed - 1);
            MultiByteToWideChar(CP_UTF8, 0, app.c_str(), -1, &wApp[0], size_needed);
        }
        // show "App name (file.exe)" when the name is known (running or just added)
        auto name = appDisplayNames.find(app);
        if (name != appDisplayNames.end())
            wApp = name->second;
        lvi.pszText = (LPWSTR)wApp.c_str();
        ListView_InsertItem(hListBlacklist, &lvi);
    }
}

void BlacklistDialog::onAddButton() {
    TCHAR buffer[512];
    GetWindowText(hComboRunningApps, buffer, 512);

    // the combo shows "App name (file.exe)": only the exe name is blacklisted
    wstring exeName = extractExeName(buffer);
    string appName;
    if (!exeName.empty()) {
        int size_needed = WideCharToMultiByte(CP_UTF8, 0, exeName.c_str(), -1, NULL, 0, NULL, NULL);
        if (size_needed > 0) {
            appName.resize(size_needed - 1);
            WideCharToMultiByte(CP_UTF8, 0, exeName.c_str(), -1, &appName[0], size_needed, NULL, NULL);
        }
    }
    
    if (!appName.empty()) {
        // remember the displayed name (e.g. picked with Browse, not running)
        wstring text = buffer;
        if (text.find(L'(') != wstring::npos) {
            string upperName = appName;
            transform(upperName.begin(), upperName.end(), upperName.begin(), toUpperChar);
            appDisplayNames[upperName] = text;
        }
        addAppToBlacklist(appName);
    }
}

void BlacklistDialog::onRemoveButton() {
    int selectedItem = ListView_GetNextItem(hListBlacklist, -1, LVNI_SELECTED);
    if (selectedItem >= 0) {
        TCHAR buffer[512];
        ListView_GetItemText(hListBlacklist, selectedItem, 0, buffer, 512);

        // the list may show "App name (file.exe)": remove by exe name
        wstring exeName = extractExeName(buffer);
        string appName;
        if (!exeName.empty()) {
            int size_needed = WideCharToMultiByte(CP_UTF8, 0, exeName.c_str(), -1, NULL, 0, NULL, NULL);
            if (size_needed > 0) {
                appName.resize(size_needed - 1);
                WideCharToMultiByte(CP_UTF8, 0, exeName.c_str(), -1, &appName[0], size_needed, NULL, NULL);
            }
        }
        
        if (!appName.empty()) {
            removeAppFromBlacklist(appName);
        }
    }
}

void BlacklistDialog::onBrowseButton() {
    OPENFILENAME ofn = {0};
    TCHAR szFile[260] = {0};
    
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hDlg;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile);
    ofn.lpstrFilter = L"Executable Files\0*.exe\0All Files\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.lpstrFileTitle = NULL;
    ofn.nMaxFileTitle = 0;
    ofn.lpstrInitialDir = NULL;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;
    
    if (GetOpenFileName(&ofn)) {
        // Extract filename from full path
        wstring fullPath = szFile;
        size_t lastSlash = fullPath.find_last_of(L"\\");
        wstring fileName = (lastSlash != wstring::npos) ? fullPath.substr(lastSlash + 1) : fullPath;
        
        // Set to combo box: "App name (file.exe)"
        SetWindowText(hComboRunningApps, describeApp(fullPath, fileName).c_str());
    }
}

void BlacklistDialog::onSelectAppButton() {
    startWindowSelection();
}

void BlacklistDialog::startWindowSelection() {
    if (isSelectingWindow) return;
    
    isSelectingWindow = true;
    
    // Change cursor to crosshair
    originalCursor = SetCursor(LoadCursor(NULL, IDC_CROSS));
    
    // Hide all OpenKey windows
    hideAllOpenKeyWindows();
    
    // Set capture to desktop and wait for click
    SetCapture(GetDesktopWindow());
    
    // Start a timer to check for mouse click
    SetTimer(hDlg, 1, 10, NULL);
}

void BlacklistDialog::endWindowSelection() {
    if (!isSelectingWindow) return;
    
    isSelectingWindow = false;
    
    // Kill timer
    KillTimer(hDlg, 1);
    
    // Release capture
    ReleaseCapture();
    
    // Restore original cursor
    if (originalCursor) {
        SetCursor(originalCursor);
        originalCursor = nullptr;
    }
    
    // Show all OpenKey windows
    showAllOpenKeyWindows();
}

LRESULT CALLBACK BlacklistDialog::MouseHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    // Simplified implementation - we'll use WM_TIMER instead
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

void BlacklistDialog::addAppToBlacklist(const string& appName) {
    string upperAppName = appName;
    transform(upperAppName.begin(), upperAppName.end(), upperAppName.begin(), toUpperChar);
    
    if (blacklistApps.find(upperAppName) == blacklistApps.end()) {
        blacklistApps.insert(upperAppName);
        saveBlacklistToFile();
        populateBlacklistView();
        
        // Clear combo box selection
        SetWindowText(hComboRunningApps, L"");
    }
}

void BlacklistDialog::removeAppFromBlacklist(const string& appName) {
    string upperAppName = appName;
    transform(upperAppName.begin(), upperAppName.end(), upperAppName.begin(), toUpperChar);
    
    auto it = blacklistApps.find(upperAppName);
    if (it != blacklistApps.end()) {
        blacklistApps.erase(it);
        saveBlacklistToFile();
        populateBlacklistView();
    }
}

INT_PTR BlacklistDialog::eventProc(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_INITDIALOG:
        this->hDlg = hDlg;
        initDialog();
        return TRUE;
        
    case WM_TIMER:
        if (wParam == 1 && isSelectingWindow) {
            // Check for left mouse button click
            if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) {
                POINT pt;
                GetCursorPos(&pt);
                
                // Get window under cursor
                HWND hWndUnderCursor = WindowFromPoint(pt);
                if (hWndUnderCursor && hWndUnderCursor != hDlg) {
                    // Get the process ID of the window
                    DWORD processId;
                    GetWindowThreadProcessId(hWndUnderCursor, &processId);
                    
                    // Get process name
                    HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
                    if (hProcess) {
                        TCHAR processName[MAX_PATH];
                        DWORD size = MAX_PATH;
                        if (QueryFullProcessImageName(hProcess, 0, processName, &size)) {
                            // Extract filename from full path
                            wstring fullPath = processName;
                            size_t lastSlash = fullPath.find_last_of(L"\\");
                            wstring fileName = (lastSlash != wstring::npos) ? fullPath.substr(lastSlash + 1) : fullPath;
                            
                            // Set to combo box: "App name (file.exe)"
                            SetWindowText(hComboRunningApps, describeApp(fullPath, fileName).c_str());
                        }
                        CloseHandle(hProcess);
                    }
                }
                
                // the timer is killed here, so the click can't trigger twice.
                // Never busy-wait for the button release on this thread: it also
                // services the low level mouse/keyboard hooks.
                endWindowSelection();
            }
            // Check for ESC key or right mouse button to cancel
            else if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000)) {
                endWindowSelection();
            }
        }
        break;
        
    case WM_COMMAND: {
        int wmId = LOWORD(wParam);
        switch (wmId) {
        case IDC_BUTTON_BLACKLIST_ADD:
            onAddButton();
            break;
        case IDC_BUTTON_BLACKLIST_REMOVE:
            onRemoveButton();
            break;
        case IDC_BUTTON_BROWSE_APP:
            onBrowseButton();
            break;
        case IDC_BUTTON_SELECT_APP:
            onSelectAppButton();
            break;
        case IDC_BUTTON_BLACKLIST_CLOSE:
        case IDCANCEL:
            AppDelegate::getInstance()->closeDialog(this);
            break;
        }
        break;
    }
    }
    
    return FALSE;
}

bool BlacklistDialog::isAppBlacklisted(const string& appName) {
    string upperAppName = appName;
    transform(upperAppName.begin(), upperAppName.end(), upperAppName.begin(), toUpperChar);
    return s_blacklistApps.find(upperAppName) != s_blacklistApps.end();
}

void BlacklistDialog::loadBlacklistApps() {
    s_blacklistApps.clear();
    
    ifstream file(blacklistFilePath().c_str());
    if (file.is_open()) {
        string line;
        while (getline(file, line)) {
            // Remove whitespace and convert to uppercase
            line.erase(remove_if(line.begin(), line.end(), isSpaceChar), line.end());
            if (!line.empty()) {
                transform(line.begin(), line.end(), line.begin(), toUpperChar);
                s_blacklistApps.insert(line);
            }
        }
        file.close();
    }
}

// Helper function for EnumWindows callback
BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam) {
    BlacklistDialog* self = reinterpret_cast<BlacklistDialog*>(lParam);
    
    // Check if window belongs to our process
    DWORD processId;
    GetWindowThreadProcessId(hwnd, &processId);
    
    if (processId == GetCurrentProcessId() && IsWindowVisible(hwnd)) {
        // Check if it's a dialog or main window
        TCHAR className[256];
        TCHAR windowTitle[256];
        GetClassName(hwnd, className, 256);
        GetWindowText(hwnd, windowTitle, 256);
        
        // Hide OpenKey dialogs (check for common dialog class names and titles)
        if (wcsstr(className, L"#32770") != nullptr || // Standard dialog class
            wcsstr(windowTitle, L"OpenKey") != nullptr) {
            
            self->hiddenWindows.push_back(hwnd);
            ShowWindow(hwnd, SW_HIDE);
        }
    }
    
    return TRUE; // Continue enumeration
}

void BlacklistDialog::hideAllOpenKeyWindows() {
    hiddenWindows.clear();
    
    // Enumerate all top-level windows
    EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(this));
}

void BlacklistDialog::showAllOpenKeyWindows() {
    // Show all previously hidden windows
    for (HWND hwnd : hiddenWindows) {
        if (IsWindow(hwnd)) {
            ShowWindow(hwnd, SW_SHOW);
        }
    }
    
    // Clear the list
    hiddenWindows.clear();
    
    // Set focus to this dialog
    SetForegroundWindow(hDlg);
}