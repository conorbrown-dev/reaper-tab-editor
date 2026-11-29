#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

void DrumEditor_Init(HINSTANCE inst, HWND mainHwnd, int cmdToggle);
void DrumEditor_Shutdown();
void DrumEditor_Open();
void DrumEditor_Toggle();
bool DrumEditor_IsOpen();
bool DrumEditor_WasOpenLastSession();
int DrumEditor_TranslateAccel(MSG* msg);
