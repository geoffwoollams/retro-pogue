#include "pch.h"
#include "Shared/Emulator.h"
#include "NES/NesConsole.h"
#include "SMS/SmsConsole.h"
#include "SMS/Debugger/SmsVdpTools.h"
#include "SNES/SnesConsole.h"
#include "Shared/BaseControlManager.h"
#include "Shared/SystemActionManager.h"

Emulator::Emulator() : _settings(this), _actions(new SystemActionManager(this)) {}

Emulator::~Emulator()
{
	// Its parts look here for things while they go
	_console.reset();
}

bool Emulator::LoadRom(VirtualFile& file, ConsoleType type)
{
	_type = type;
	shared_ptr<IConsole> console;
	switch(type) {
		case ConsoleType::Nes: console.reset(new NesConsole(this)); break;
		case ConsoleType::Snes: console.reset(new SnesConsole(this)); break;
		default: console.reset(new SmsConsole(this)); break;
	}
	if(console->LoadRom(file) != LoadRomResult::Success) {
		return false;
	}
	_rom.Format = console->GetRomFormat();
	_rom.DipSwitches = console->GetDipSwitchInfo();
	_console = console;
	_console->GetControlManager()->UpdateControlDevices();
	_console->GetControlManager()->UpdateInputState();
	return true;
}

void Emulator::SaveBattery()
{
	_console->SaveBattery();
	_console->GetControlManager()->SaveBattery();
}

uint64_t Emulator::GetTime()
{
	return _console ? _time + (GetMasterClock() - _timeClock) / GetMasterClockRate() : _time;
}

void Emulator::SetTime(uint64_t seconds)
{
	_time = seconds;
	_timeClock = _console ? GetMasterClock() : 0;
}

void Emulator::ProcessEndOfFrame()
{
	_console->GetControlManager()->ProcessEndOfFrame();
}

// Not the original's: that one starts its random numbers differently each time
EmuSettings::EmuSettings(Emulator* emu) : _emu(emu), _flags(0), _debuggerFlags(0) {}

void EmuSettings::Serialize(Serializer& s) {}

SnesConfig& EmuSettings::GetSnesConfig() { return _snes; }
void EmuSettings::SetSnesConfig(SnesConfig& config) { _snes = config; }
GameboyConfig& EmuSettings::GetGameboyConfig() { return _gameboy; }
NesConfig& EmuSettings::GetNesConfig() { return _nes; }
SmsConfig& EmuSettings::GetSmsConfig() { return _sms; }
CvConfig& EmuSettings::GetCvConfig() { return _cv; }
VideoConfig& EmuSettings::GetVideoConfig() { return _video; }
InputConfig& EmuSettings::GetInputConfig() { return _input; }
EmulationConfig& EmuSettings::GetEmulationConfig() { return _emulation; }
OverscanDimensions EmuSettings::GetOverscan() { return {}; }
uint32_t EmuSettings::GetEmulationSpeed() { return 100; }
bool EmuSettings::IsInputEnabled() { return true; }
int EmuSettings::GetRandomValue(int maxValue) { return (int)(_mt() % ((uint32_t)maxValue + 1)); }
bool EmuSettings::GetRandomBool() { return GetRandomValue(1) == 1; }

void EmuSettings::InitializeRam(RamState state, void* data, uint32_t length)
{
	memset(data, state == RamState::AllOnes ? 0xFF : 0, length);
}

GameConfig& EmuSettings::GetGameConfig() { return _game; }
void EmuSettings::SetFlagState(EmulationFlags flag, bool enabled) {}
void EmuSettings::ClearFlag(EmulationFlags flag) {}

void SmsVdpTools::SetMemoryAccessData(uint16_t scanline, SmsVdpMemAccess* data, uint16_t scanlineCount) {}
