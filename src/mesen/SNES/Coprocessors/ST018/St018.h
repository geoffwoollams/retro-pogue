#pragma once
#include "SNES/Coprocessors/BaseCoprocessor.h"
#include "SNES/Coprocessors/ST018/St018Types.h"

class SnesConsole;

// Its program can't come with this one: the host doesn't start the one game that has it
class St018 : public BaseCoprocessor
{
public:
	St018(SnesConsole*) {}
	void Run() override {}
	void Reset() override {}
	void Serialize(Serializer&) override {}
	uint8_t Read(uint32_t) override { return 0; }
	uint8_t Peek(uint32_t) override { return 0; }
	void PeekBlock(uint32_t, uint8_t*) override {}
	void Write(uint32_t, uint8_t) override {}
	AddressInfo GetAbsoluteAddress(uint32_t) override { return { -1, MemoryType::None }; }
	AddressInfo GetArmAbsoluteAddress(uint32_t) { return { -1, MemoryType::None }; }
	int GetArmRelativeAddress(AddressInfo&) { return -1; }
	St018State& GetState() { return _state; }

private:
	St018State _state = {};
};
