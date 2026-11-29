#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

void TabEditor_Init(HINSTANCE inst, HWND mainHwnd, int cmdToggle);
void TabEditor_Shutdown();
void TabEditor_Open();
void TabEditor_Toggle();
bool TabEditor_IsOpen();
bool TabEditor_WasOpenLastSession();
int TabEditor_TranslateAccel(MSG* msg);
