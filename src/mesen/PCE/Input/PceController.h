#pragma once
#include "Shared/BaseControlDevice.h"

class PceController : public BaseControlDevice
{
public:
	PceController(Emulator* emu, uint8_t port, KeyMappingSet keys) : BaseControlDevice(emu, ControllerType::None, port, keys) {}
	uint8_t ReadRam(uint16_t) override { return 0; }
	void WriteRam(uint16_t, uint8_t) override {}
};
