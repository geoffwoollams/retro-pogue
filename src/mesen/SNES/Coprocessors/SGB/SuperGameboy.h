#pragma once
#include "Gameboy/Gameboy.h"
#include "SNES/Coprocessors/BaseCoprocessor.h"

class SnesConsole;

class SuperGameboy : public BaseCoprocessor
{
public:
	SuperGameboy(SnesConsole*, Gameboy*) {}
	void Reset() override {}
	void Serialize(Serializer&) override {}
	uint8_t Read(uint32_t) override { return 0; }
	uint8_t Peek(uint32_t) override { return 0; }
	void PeekBlock(uint32_t, uint8_t*) override {}
	void Write(uint32_t, uint8_t) override {}
	AddressInfo GetAbsoluteAddress(uint32_t) override { return { -1, MemoryType::None }; }
	void UpdateClockRatio() {}
};
