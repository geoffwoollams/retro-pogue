#pragma once
#include "pch.h"

#define LogDebug(msg)
#define LogDebugIf(cond, msg)

class MessageManager
{
public:
	static void DisplayMessage(string title, string message, string param1 = "", string param2 = "") {}
	static void Log(string message = "") {}
};
