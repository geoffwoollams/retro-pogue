#pragma once
#include "pch.h"
#include "Shared/Emulator.h"
#include "Shared/MessageManager.h"

enum class FirmwareType { DSP1, DSP1B, DSP2, DSP3, DSP4, ST010, ST011, ST018 };

// The Famicom Disk System's program, if the player gave it, and no others
class FirmwareHelper
{
public:
	static bool LoadDspFirmware(Emulator* emu, FirmwareType type, string combined, string program, string data, vector<uint8_t>& programRom, vector<uint8_t>& dataRom, vector<uint8_t>& embedded, uint32_t programSize = 0x1800, uint32_t dataSize = 0x800)
	{
		if(embedded.size() != programSize + dataSize) {
			return false;
		}
		// Some copies of games have it after the game itself
		programRom.assign(embedded.begin(), embedded.begin() + programSize);
		dataRom.assign(embedded.begin() + programSize, embedded.end());
		return true;
	}
	static bool LoadFdsFirmware(Emulator* emu, uint8_t** biosRom)
	{
		if(Fds.size() != 0x2000) {
			return false;
		}
		*biosRom = new uint8_t[Fds.size()];
		memcpy(*biosRom, Fds.data(), Fds.size());
		return true;
	}
	static bool LoadSt018Firmware(Emulator* emu, vector<uint8_t>& out) { return false; }
	static bool LoadBsxFirmware(Emulator* emu, uint8_t** prgRom, uint32_t& prgSize) { return false; }
	static bool LoadSufamiTurboFirmware(Emulator* emu, vector<uint8_t>& data) { return false; }
	static bool LoadSgbFirmware(Emulator* emu, uint8_t** prgRom, uint32_t& prgSize, bool useSgb2, bool promptForFirmware) { return false; }
	static bool LoadStudyBoxFirmware(Emulator* emu, uint8_t** biosRom) { return false; }
	static bool LoadSmsBios(Emulator* emu, vector<uint8_t>& biosRom, bool forGameGear) { return false; }
	static bool LoadColecoVisionBios(Emulator* emu, vector<uint8_t>& biosRom) { return false; }
	static bool LoadYmf288AdpcmRom(Emulator* emu, vector<uint8_t>& romData) { return false; }

	static inline vector<uint8_t> Fds;
};
