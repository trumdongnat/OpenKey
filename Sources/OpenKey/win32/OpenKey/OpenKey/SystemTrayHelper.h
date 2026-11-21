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
#pragma once
#include "stdafx.h"

//Messages posted from the keyboard hook / win event callback to the main window.
//Slow work (registry, shell, dialogs) must not run inside the hook callback,
//otherwise Windows may silently remove the low level hook.
#define WM_OPENKEY_LANGUAGE_CHANGED		(WM_APP + 1)
#define WM_OPENKEY_SAVE_SMART_SWITCH	(WM_APP + 2)
#define WM_OPENKEY_QUICK_CONVERT		(WM_APP + 3)
#define WM_OPENKEY_TABLE_CODE			(WM_APP + 4) //wParam: code table
#define WM_OPENKEY_BLACKLIST_BLOCKED	(WM_APP + 5)
#define WM_OPENKEY_RESET_HOOKS			(WM_APP + 6)
#define WM_OPENKEY_UPDATE_AVAILABLE		(WM_APP + 7) //wParam: new string (receiver deletes)
#define WM_OPENKEY_UPDATE_LATEST		(WM_APP + 8) //manual check: already the latest version

class SystemTrayHelper {
private:
	static void CALLBACK WaitToCreateFakeWindow(HWND hwnd, UINT uMsg, UINT timerId, DWORD dwTime);
	static HWND createFakeWindow(const HINSTANCE& hIns);
	static void createPopupMenu();

	static void _createSystemTrayIcon(const HINSTANCE& hIns);
public:
	static void createSystemTrayIcon(const HINSTANCE& hIns);
	static void updateData();
	static void removeSystemTray();
	static void showBalloonNotification(LPCTSTR title, LPCTSTR message, DWORD icon = NIIF_INFO);
	static HWND getWindow();
	//post a WM_OPENKEY_* message to the main window; returns false if no window yet
	static bool postToMain(UINT message, WPARAM wParam = 0);
};

