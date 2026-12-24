#pragma once
#include "pch.h"
#include "Shared/CpuType.h"

enum class CheatType : uint8_t { NesGameGenie };

struct InternalCheatCode
{
	uint32_t Address = 0;
	uint8_t Value = 0;
	CheatType Type = {};
};

// There are no cheats
class CheatManager
{
public:
	vector<InternalCheatCode>& GetRamRefreshCheats(CpuType cpuType) { return _none; }
	void RefreshRamCheats(CpuType cpuType) {}
	template<CpuType cpuType> __forceinline constexpr bool HasCheats() { return false; }
	template<CpuType cpuType> void ApplyCheat(uint32_t addr, uint8_t& value) {}

private:
	vector<InternalCheatCode> _none;
};
