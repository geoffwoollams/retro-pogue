#pragma once
#include "pch.h"

class SnesPpuTools
{
public:
	void SetPpuScanlineState(uint16_t, uint8_t, int32_t, int32_t, int32_t, int32_t) {}
	void SetPpuRowBuffers(uint16_t, uint16_t, uint16_t, uint16_t*, uint16_t*) {}
};
