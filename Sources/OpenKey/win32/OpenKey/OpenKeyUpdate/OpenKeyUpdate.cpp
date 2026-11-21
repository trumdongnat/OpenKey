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

#include "framework.h"
#include "OpenKeyUpdate.h"
#include <Urlmon.h>
#include <fstream>
#include <sstream>
#include <string>
#pragma comment(lib, "Urlmon.lib")

using namespace std;

INT_PTR CALLBACK MainDialogProcess(HWND, UINT, WPARAM, LPARAM);
void StartUpdate();
HWND hDlg;
int APIENTRY wWinMain(_In_ HINSTANCE hInstance,
                     _In_opt_ HINSTANCE hPrevInstance,
                     _In_ LPWSTR    lpCmdLine,
                     _In_ int       nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

	hDlg = CreateDialogParam(hInstance, MAKEINTRESOURCE(IDD_DIALOG_UPDATER), 0, MainDialogProcess, 0);
	ShowWindow(hDlg, SW_SHOWNORMAL);
 
	MSG msg;
	// Main message loop:
	while (GetMessage(&msg, nullptr, 0, 0)) {
		if (!IsDialogMessage(hDlg, &msg)) {
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
	}
	return 0;
}

// Message handler for about box.
INT_PTR CALLBACK MainDialogProcess(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
	switch (message) {
	case WM_INITDIALOG:{
		HICON hIcon = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(IDI_OPENKEYUPDATE));
		if (hIcon) {
			SendMessage(hDlg, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
		}
		StartUpdate();
		return (INT_PTR)TRUE;
	}
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(hDlg, LOWORD(wParam));
            return (INT_PTR)TRUE;
        }
        break;
    }
    return (INT_PTR)FALSE;
}

static void ShowUpdateError() {
	MessageBox(hDlg, _T("Có lỗi trong quá trình cập nhật, vui lòng thử lại sau!"), _T("OpenKey Update"), MB_OK);
}

//folder that contains OpenKeyUpdate.exe (= the OpenKey install folder), with a trailing backslash.
//The current directory is not reliable (OpenKey may be started from anywhere).
static wstring GetAppDirectory() {
	WCHAR exePath[MAX_PATH];
	GetModuleFileName(NULL, exePath, MAX_PATH);
	wstring dir = exePath;
	size_t lastSlash = dir.find_last_of(L'\\');
	return lastSlash != wstring::npos ? dir.substr(0, lastSlash + 1) : wstring();
}

static bool FileExists(const wstring& path) {
	DWORD attr = GetFileAttributes(path.c_str());
	return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

//run a command hidden and wait for it to finish; returns true on exit code 0
static bool RunAndWait(wstring commandLine, DWORD timeoutMs) {
	STARTUPINFO si = { sizeof(si) };
	si.dwFlags = STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_HIDE;
	PROCESS_INFORMATION pi = { 0 };
	if (!CreateProcess(NULL, &commandLine[0], NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
		return false;
	DWORD exitCode = 1;
	if (WaitForSingleObject(pi.hProcess, timeoutMs) == WAIT_OBJECT_0)
		GetExitCodeProcess(pi.hProcess, &exitCode);
	else
		TerminateProcess(pi.hProcess, 1);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return exitCode == 0;
}

//replace target with source; OpenKey may still be shutting down, so retry for a while
static bool ReplaceFileRetry(const wstring& source, const wstring& target) {
	for (int i = 0; i < 50; i++) {
		if (MoveFileEx(source.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED))
			return true;
		Sleep(200);
	}
	return false;
}

DWORD WINAPI UpdateThreadFunction(LPVOID lpParam) {
	const wstring appDir = GetAppDirectory();
	const wstring versionPath = appDir + L"_OpenKey.tempf";
	HRESULT res = URLDownloadToFile(NULL, L"https://raw.githubusercontent.com/tuyenvm/OpenKey/master/version.json", versionPath.c_str(), 0, NULL);
	if (res != S_OK) {
		ShowUpdateError();
		ExitProcess(0);
		return 0;
	}

	wstring data;
	{
		std::wifstream t(versionPath.c_str());
		std::wstringstream buffer;
		buffer << t.rdbuf();
		data = buffer.str();
	}
	DeleteFile(versionPath.c_str());

	//simple parse, every step checked (substr on npos throws and crashed the updater)
	wstring versionName;
	size_t pos = data.find(L"latestWinVersion");
	if (pos != wstring::npos) pos = data.find(L"\"versionName\":", pos);
	if (pos != wstring::npos) pos = data.find(L'"', pos + 14);
	if (pos != wstring::npos) {
		size_t end = data.find(L'"', pos + 1);
		if (end != wstring::npos)
			versionName = data.substr(pos + 1, end - pos - 1);
	}
	if (versionName.empty() || versionName.size() > 32) {
		ShowUpdateError();
		ExitProcess(0);
		return 0;
	}

	//download zip file
	WCHAR updateUrl[512];
	wsprintf(updateUrl, TEXT("https://github.com/tuyenvm/OpenKey/releases/download/%s/OpenKey%s-Windows.zip"),
		versionName.c_str(),
		versionName.c_str());
	const wstring zipPath = appDir + L"_OpenKeyUpdate.zip";
	const wstring extractDir = appDir + L"_OpenKeyUpdate";
	res = URLDownloadToFile(NULL, updateUrl, zipPath.c_str(), 0, NULL);

	bool success = false;
	if (res == S_OK) {
		//extract and WAIT for it (it used to be a fixed Sleep(5000))
		wstring command = L"powershell.exe -NoP -NonI -Command \"Expand-Archive -Force -LiteralPath '" +
			zipPath + L"' -DestinationPath '" + extractDir + L"'\"";
		if (RunAndWait(command, 2 * 60 * 1000)) {
			//only replace the exe(s) that are installed, and only once the new file
			//really exists: the old exe used to be deleted before extracting
			const wchar_t* exeNames[] = { L"OpenKey64.exe", L"OpenKey32.exe" };
			bool replacedAny = false, failed = false;
			for (const wchar_t* exeName : exeNames) {
				wstring target = appDir + exeName;
				wstring source = extractDir + L"\\" + exeName;
				if (!FileExists(target) || !FileExists(source))
					continue;
				if (ReplaceFileRetry(source, target))
					replacedAny = true;
				else
					failed = true;
			}
			success = replacedAny && !failed;
		}
	}

	//clean up
	DeleteFile(zipPath.c_str());
	DeleteFile((extractDir + L"\\OpenKeyUpdate.exe").c_str());
	DeleteFile((extractDir + L"\\OpenKey64.exe").c_str());
	DeleteFile((extractDir + L"\\OpenKey32.exe").c_str());
	RemoveDirectory(extractDir.c_str());

	if (success)
		MessageBox(hDlg, _T("Bạn đã cập nhật OpenKey bản mới nhất thành công!"), _T("OpenKey Update"), MB_OK);
	else
		ShowUpdateError();
	ExitProcess(0);
	return 0;
}

void StartUpdate() {
	DWORD hThread;
	HANDLE t = CreateThread(
							NULL,                   // default security attributes
							0,                      // use default stack size  
							UpdateThreadFunction,       // thread function name
							0,          // argument to thread function 
							0,                      // use default creation flags 
							&hThread);   // returns the thread identifier 
}