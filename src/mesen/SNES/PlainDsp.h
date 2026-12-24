#pragma once
#include "SNES/Coprocessors/BaseCoprocessor.h"
#include "SNES/CartTypes.h"

class SnesConsole;
class Emulator;

// The chips of the DSP and ST01x kind, by what they do for a game and not by the program in them
class PlainDsp : public BaseCoprocessor
{
public:
	// Null: not one of those that are known
	static PlainDsp* Make(CoprocessorType type, SnesConsole* console);
	~PlainDsp();

	void Reset() override;
	void Serialize(Serializer& s) override;
	void LoadBattery() override;
	void SaveBattery() override;

	uint8_t Read(uint32_t addr) override;
	uint8_t Peek(uint32_t) override { return 0; }
	void PeekBlock(uint32_t, uint8_t* output) override { memset(output, 0, 0x1000); }
	void Write(uint32_t addr, uint8_t value) override;
	AddressInfo GetAbsoluteAddress(uint32_t) override { return { -1, MemoryType::None }; }

private:
	PlainDsp(CoprocessorType type, SnesConsole* console);

	Emulator* _emu;
	CoprocessorType _type;
	uint32_t _registerMask = 0;
	vector<uint8_t> _contents;

	void Take();
	void Move(bool out);
};
