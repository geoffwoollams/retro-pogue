#pragma once
#include "Core/Shared/Interfaces/IConsole.h"
#include "Shared/Emulator.h"

class SuperGameboy;

// Game Boy games have a core of their own: there are none in a Super Game Boy
class Gameboy : public ISerializable
{
public:
	static constexpr int HeaderOffset = 0x134;

	Gameboy(Emulator*, bool) {}
	void Serialize(Serializer&) override {}
	uint8_t* DebugGetMemory(MemoryType) { return nullptr; }
	uint32_t DebugGetMemorySize(MemoryType) { return 0; }
	void LoadBattery() {}
	void SaveBattery() {}
	LoadRomResult LoadRom(VirtualFile&) { return LoadRomResult::Failure; }
	bool IsSgb() { return false; }
	void PowerOn(SuperGameboy*) {}
	void RunApu() {}
	void GetConsoleState(BaseState&, ConsoleType) {}
	TimingInfo GetTimingInfo(CpuType) { return {}; }
	AddressInfo GetAbsoluteAddress(uint16_t) { return { -1, MemoryType::None }; }
	int32_t GetRelativeAddress(AddressInfo&) { return -1; }
};
