#pragma once
#include "Shared/Video/BaseVideoFilter.h"

class SmsDefaultVideoFilter : public BaseVideoFilter
{
public:
	SmsDefaultVideoFilter(Emulator* emu, class SmsConsole*) : BaseVideoFilter(emu) {}
};
