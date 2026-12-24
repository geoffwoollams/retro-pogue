#pragma once
#include "pch.h"
#include "Shared/SettingTypes.h"

class Emulator;

// The host draws the picture: of the filters only the colours are used
class BaseVideoFilter
{
protected:
	Emulator* _emu = nullptr;
	FrameInfo _baseFrameInfo = {}, _frameInfo = {};
	void InitConversionMatrix(double, double) {}
	void ApplyColorOptions(uint8_t&, uint8_t&, uint8_t&, double, double) {}
	virtual void ApplyFilter(uint16_t* ppuOutputBuffer) {}
	virtual void OnBeforeApplyFilter() {}
	virtual FrameInfo GetFrameInfo() { return {}; }

public:
	BaseVideoFilter(Emulator* emu) : _emu(emu) {}
	virtual ~BaseVideoFilter() {}
	uint32_t* GetOutputBuffer() { return nullptr; }
	virtual OverscanDimensions GetOverscan() { return {}; }
};
