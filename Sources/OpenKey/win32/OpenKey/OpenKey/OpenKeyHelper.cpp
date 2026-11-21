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
#include "OpenKeyHelper.h"
#include <stdarg.h>
#include <Urlmon.h>
#include <fstream>
#include <sstream>

#pragma comment(lib, "version.lib")
#pragma comment(lib, "Urlmon.lib")

static BYTE* _regData = 0;

static LPCTSTR sk = TEXT("SOFTWARE\\TuyenMai\\OpenKey");
static HKEY hKey;
static LPCTSTR _runOnStartupKeyPath = _T("Software\\Microsoft\\Windows\\CurrentVersion\\Run");
static TCHAR _executePath[MAX_PATH];
static bool _hasGetPath = false;

static DWORD _cacheProcessId = 0;
static string _exeNameUtf8 = "TheOpenKeyProject";
static string _unknownProgram = "UnknownProgram";
static string* _cachedAppName = &_exeNameUtf8; //result for _cacheProcessId

int CF_RTF = RegisterClipboardFormat(_T("Rich Text Format"));
int CF_HTML = RegisterClipboardFormat(_T("HTML Format"));
int CF_OPENKEY = RegisterClipboardFormat(_T("OpenKey Format"));

bool OpenKeyHelper::openKey() {
	//open or create the key with full access (creating it with KEY_CREATE_SUB_KEY
	//only didn't allow writing values, so settings were lost on the first run)
	LONG nError = RegCreateKeyEx(HKEY_CURRENT_USER, sk, NULL, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &hKey, NULL);
	if (nError != ERROR_SUCCESS) {
		LOG(L"result %d\n", nError);
		hKey = NULL;
		return false;
	}
	return true;
}

void OpenKeyHelper::setRegInt(LPCTSTR key, const int & val) {
	if (!openKey())
		return;
	RegSetValueEx(hKey, key, 0, REG_DWORD, (LPBYTE)&val, sizeof(val));
	RegCloseKey(hKey);
}

int OpenKeyHelper::getRegInt(LPCTSTR key, const int & defaultValue) {
	if (!openKey())
		return defaultValue;
	int val = defaultValue;
	DWORD size = sizeof(val);
	if (ERROR_SUCCESS != RegQueryValueEx(hKey, key, 0, 0, (LPBYTE)&val, &size)) {
		val = defaultValue;
	}
	RegCloseKey(hKey);
	return val;
}

void OpenKeyHelper::setRegBinary(LPCTSTR key, const BYTE * pData, const int & size) {
	if (!openKey())
		return;
	RegSetValueEx(hKey, key, 0, REG_BINARY, pData, size);
	RegCloseKey(hKey);
}

BYTE * OpenKeyHelper::getRegBinary(LPCTSTR key, DWORD& outSize) {
	outSize = 0;
	if (_regData) {
		delete[] _regData;
		_regData = NULL;
	}
	if (!openKey())
		return NULL;
	//size is only reported when the read actually succeeded
	DWORD size = 0;
	if (ERROR_SUCCESS == RegQueryValueEx(hKey, key, 0, 0, 0, &size) && size > 0) {
		_regData = new BYTE[size];
		if (ERROR_SUCCESS == RegQueryValueEx(hKey, key, 0, 0, _regData, &size)) {
			outSize = size;
		} else {
			delete[] _regData;
			_regData = NULL;
		}
	}
	RegCloseKey(hKey);
	return _regData;
}

void OpenKeyHelper::registerRunOnStartup(const int& val) {
	if (val) {
		if (vRunAsAdmin) {
			string path = wideStringToUtf8(getFullPath());
			char buff[MAX_PATH];
			sprintf_s(buff, "schtasks /create /sc onlogon /tn OpenKey /rl highest /tr \"%s\" /f", path.c_str());
			WinExec(buff, SW_HIDE);
		} else {
			RegOpenKeyEx(HKEY_CURRENT_USER, _runOnStartupKeyPath, NULL, KEY_ALL_ACCESS, &hKey);
			wstring path = getFullPath();
			RegSetValueEx(hKey, _T("OpenKey"), 0, REG_SZ, (byte*)path.c_str(), ((DWORD)path.size() + 1) * sizeof(TCHAR));
			RegCloseKey(hKey);
		}
	} else {
		RegOpenKeyEx(HKEY_CURRENT_USER, _runOnStartupKeyPath, NULL, KEY_ALL_ACCESS, &hKey);
		RegDeleteValue(hKey, _T("OpenKey"));
		RegCloseKey(hKey);
		WinExec("schtasks /delete  /tn OpenKey /f", SW_HIDE);
	}
}

LPTSTR OpenKeyHelper::getExecutePath() {
	if (!_hasGetPath) {
		HMODULE hModule = GetModuleHandleW(NULL);
		GetModuleFileNameW(hModule, _executePath, MAX_PATH);
		_hasGetPath = true;
	}
	return _executePath;
}

string& OpenKeyHelper::getFrontMostAppExecuteName() {
	DWORD processId = 0;
	GetWindowThreadProcessId(GetForegroundWindow(), &processId);
	if (processId != 0 && processId == _cacheProcessId) {
		return *_cachedAppName;
	}
	_cacheProcessId = processId;

	//PROCESS_QUERY_LIMITED_INFORMATION also works for elevated (admin) processes,
	//PROCESS_QUERY_INFORMATION | PROCESS_VM_READ fails for them and the previous
	//app name used to be returned instead.
	WCHAR exePath[MAX_PATH * 2];
	DWORD size = (DWORD)(sizeof(exePath) / sizeof(WCHAR));
	BOOL ok = FALSE;
	HANDLE proc = processId ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId) : NULL;
	if (proc) {
		ok = QueryFullProcessImageNameW(proc, 0, exePath, &size);
		CloseHandle(proc);
	}
	if (!ok || size == 0) {
		_cachedAppName = &_unknownProgram;
		return _unknownProgram;
	}

	LPCWSTR exeName = wcsrchr(exePath, L'\\');
	exeName = exeName ? exeName + 1 : exePath;
	if (_wcsicmp(exeName, L"OpenKey64.exe") == 0 ||
		_wcsicmp(exeName, L"OpenKey32.exe") == 0 ||
		_wcsicmp(exeName, L"explorer.exe") == 0) {
		//keep the last real application
		_cachedAppName = &_exeNameUtf8;
		return _exeNameUtf8;
	}
	//WideCharToMultiByte never throws (wstring_convert would on invalid UTF-16)
	int nameLength = lstrlenW(exeName);
	int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, exeName, nameLength, NULL, 0, NULL, NULL);
	_exeNameUtf8.assign(sizeNeeded, 0);
	if (sizeNeeded > 0)
		WideCharToMultiByte(CP_UTF8, 0, exeName, nameLength, &_exeNameUtf8[0], sizeNeeded, NULL, NULL);
	_cachedAppName = &_exeNameUtf8;
	return _exeNameUtf8;
}

string & OpenKeyHelper::getLastAppExecuteName() {
	if (!vUseSmartSwitchKey)
		return getFrontMostAppExecuteName();
	return _exeNameUtf8;
}

wstring OpenKeyHelper::getFullPath() {
	HMODULE hModule = GetModuleHandle(NULL);
	TCHAR path[MAX_PATH];
	GetModuleFileName(hModule, path, MAX_PATH);
	wstring rs(path);
	return rs;
}

//Another app may hold the clipboard for a moment: retry briefly.
static bool openClipboardRetry() {
	for (int i = 0; i < 5; i++) {
		if (OpenClipboard(nullptr))
			return true;
		Sleep(5);
	}
	return false;
}

//Copy a block of memory into a new movable global handle for SetClipboardData
static HGLOBAL makeClipboardData(const void* data, size_t bytes) {
	HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
	if (!hMem)
		return NULL;
	void* p = GlobalLock(hMem);
	if (!p) {
		GlobalFree(hMem);
		return NULL;
	}
	memcpy(p, data, bytes);
	GlobalUnlock(hMem);
	return hMem;
}

//Put data on the clipboard; on success the clipboard owns the memory
static void setClipboardDataOwned(UINT type, const void* data, size_t bytes) {
	HGLOBAL hMem = makeClipboardData(data, bytes);
	if (hMem && !SetClipboardData(type, hMem))
		GlobalFree(hMem);
}

wstring OpenKeyHelper::getClipboardText(const int& type) {
	if (!openClipboardRetry()) {
		return _T("");
	}
	wstring text;
	HANDLE hData = GetClipboardData(type);
	if (hData) {
		wchar_t* pszText = static_cast<wchar_t*>(GlobalLock(hData));
		if (pszText) {
			text = pszText;
			GlobalUnlock(hData);
		}
	}
	CloseClipboard(); //always release, otherwise every other app is locked out
	return text;
}

void OpenKeyHelper::setClipboardText(LPCTSTR data, const int & len, const int& type) {
	if (!openClipboardRetry())
		return;
	EmptyClipboard();
	setClipboardDataOwned(type, data, len * sizeof(WCHAR));
	CloseClipboard();
}

bool OpenKeyHelper::quickConvert() {
	//read data from clipboard
	//support Unicode raw string and HTML

	if (!openClipboardRetry()) {
		return false;
	}

	string dataHTML;
	wstring dataUnicode;
	bool hasHTML = false, hasUnicode = false;

	//HTML (CF_HTML is UTF-8 text)
	HANDLE hData = GetClipboardData(CF_HTML);
	if (hData) {
		char* pHTML = static_cast<char*>(GlobalLock(hData));
		if (pHTML) {
			dataHTML = pHTML; //copy while locked
			GlobalUnlock(hData);
			hasHTML = true;
		}
	}

	//UNICODE
	hData = GetClipboardData(CF_UNICODETEXT);
	if (hData) {
		wchar_t* pUnicode = static_cast<wchar_t*>(GlobalLock(hData));
		if (pUnicode) {
			dataUnicode = pUnicode; //copy while locked
			GlobalUnlock(hData);
			hasUnicode = true;
		}
	}

	if (!hasHTML && !hasUnicode) {
		CloseClipboard();
		return false;
	}

	if (hasHTML)
		dataHTML = convertUtil(dataHTML);
	if (hasUnicode)
		dataUnicode = utf8ToWideString(convertUtil(wideStringToUtf8(dataUnicode)));

	//clipboard is still open: replace its content with the converted data only
	EmptyClipboard();
	if (hasHTML)
		setClipboardDataOwned(CF_HTML, dataHTML.c_str(), dataHTML.size() + 1);
	if (hasUnicode)
		setClipboardDataOwned(CF_UNICODETEXT, dataUnicode.c_str(), (dataUnicode.size() + 1) * sizeof(wchar_t));

	CloseClipboard();
	return true;
}

DWORD OpenKeyHelper::getVersionNumber() {
	// get the filename of the executable containing the version resource
	TCHAR szFilename[MAX_PATH + 1] = { 0 };
	if (GetModuleFileName(NULL, szFilename, MAX_PATH) == 0) {
		return 0;
	}

	// allocate a block of memory for the version info
	DWORD dummy;
	UINT dwSize = GetFileVersionInfoSize(szFilename, &dummy);
	if (dwSize == 0) {
		return 0;
	}
	std::vector<BYTE> data(dwSize);

	// load the version info
	if (!GetFileVersionInfo(szFilename, NULL, dwSize, &data[0])) {
		return 0;
	}

	LPBYTE lpBuffer = NULL;

	if (VerQueryValue(&data[0], _T("\\"), (VOID FAR * FAR*) & lpBuffer, &dwSize)) {
		if (dwSize) {
			VS_FIXEDFILEINFO* verInfo = (VS_FIXEDFILEINFO*)lpBuffer;
			if (verInfo->dwSignature == 0xfeef04bd) {
				return ((verInfo->dwFileVersionMS >> 16) & 0xffff) |
					(((verInfo->dwFileVersionMS >> 0) & 0xffff) << 8) |
					(((verInfo->dwFileVersionLS >> 16) & 0xffff) << 16);
			}
		}
	}

	return 0;
}

wstring OpenKeyHelper::getVersionString() {
	TCHAR versionBuffer[MAX_PATH];
	DWORD ver = getVersionNumber();
	wsprintfW(versionBuffer, _T("%d.%d.%d"), ver & 0xFF, (ver>>8) & 0xFF, (ver >> 16) & 0xFF);
	return wstring(versionBuffer);

	// get the filename of the executable containing the version resource
	TCHAR szFilename[MAX_PATH + 1] = { 0 };
	if (GetModuleFileName(NULL, szFilename, MAX_PATH) == 0) { 
		return _T("");
	}
}

wstring OpenKeyHelper::getContentOfUrl(LPCTSTR url){
	//GetTempPathW: GetTempPath2 needs Windows 11 / recent Windows 10 builds.
	//Build the file name in a separate buffer: wsprintf source and destination must not overlap.
	WCHAR tempDir[MAX_PATH];
	WCHAR path[MAX_PATH + 32];
	if (GetTempPathW(MAX_PATH, tempDir) == 0)
		return L"";
	wsprintf(path, TEXT("%s_OpenKey.tempf"), tempDir);
	HRESULT res = URLDownloadToFile(NULL, url, path, 0, NULL);
	
	if (res == S_OK) {
		std::wifstream t(path);
		std::wstringstream buffer;
		buffer << t.rdbuf();
		t.close();
		DeleteFile(path);
		return buffer.str();
	} else if (res == E_OUTOFMEMORY) {
		
	} else if (res == INET_E_DOWNLOAD_FAILURE) {
		
	} else {
		
	}
	return L"";
}