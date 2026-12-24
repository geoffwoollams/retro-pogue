#pragma once
#include "Shared/Video/BaseVideoFilter.h"

class SmsNtscFilter : public BaseVideoFilter
{
public:
	SmsNtscFilter(Emulator* emu, class SmsConsole*) : BaseVideoFilter(emu) {}
};
