#pragma once
#include "pch.h"
#include "Shared/SettingTypes.h"
#include "Shared/ControlDeviceState.h"
#include "Shared/Interfaces/IKeyManager.h"

// Controllers are not drawn
class InputHud
{
public:
	void DrawMousePosition(MousePosition) {}
	void DrawOutline(int, int) {}
	void DrawButton(int, int, int, int, bool) {}
	void DrawNumber(int, int, int) {}
	void EndDrawController() {}
	int GetControllerIndex() { return 0; }
};
