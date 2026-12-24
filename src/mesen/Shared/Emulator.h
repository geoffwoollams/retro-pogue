// What MesenCE's consoles are run by. This takes the place of its own class: here there is no debugger, no thread, no file and no clock.
#pragma once
#include "pch.h"
#include "Core/Debugger/DebugTypes.h"
#include "Core/Debugger/DebugUtilities.h"
#include "Core/Shared/Interfaces/IConsole.h"
#include "Core/Shared/Audio/AudioPlayerTypes.h"
#include "Shared/EmuSettings.h"
#include "Shared/BatteryManager.h"
#include "Shared/CheatManager.h"
#include "Shared/EventType.h"
#include "Shared/NotificationManager.h"
#include "Shared/RewindManager.h"
#include "Shared/Audio/SoundMixer.h"
#include "Shared/Video/VideoDecoder.h"
#include "Utilities/SimpleLock.h"
#include "Utilities/FolderUtilities.h"
#include "Utilities/VirtualFile.h"

class SystemActionManager;
class BaseControlManager;
enum class HashType { Sha1, Sha1Cheat };

struct ConsoleMemoryInfo
{
	void* Memory;
	uint32_t Size;
};

// Parts of the original that never do anything here
struct NoDebugger { void* GetPpuTools(CpuType) { return nullptr; } };
struct NoGameClient { bool Connected() { return false; } };
struct NoMovieManager { bool Playing() { return false; } bool Recording() { return false; } };
struct NoVideoRenderer { bool IsRecording() { return false; } };
struct EmulatorLock { ~EmulatorLock() {} };

class Emulator
{
public:
	Emulator();
	~Emulator();

	bool LoadRom(VirtualFile& file, ConsoleType type);
	void RunFrame() { _console->RunFrame(); }
	void SaveBattery();

	EmuSettings* GetSettings() { return &_settings; }
	BatteryManager* GetBatteryManager() { return &_battery; }
	CheatManager* GetCheatManager() { return &_cheats; }
	NotificationManager* GetNotificationManager() { return &_notifications; }
	RewindManager* GetRewindManager() { return &_rewind; }
	SoundMixer* GetSoundMixer() { return &_sound; }
	VideoDecoder* GetVideoDecoder() { return &_video; }
	shared_ptr<SystemActionManager> GetSystemActionManager() { return _actions; }

	RomInfo& GetRomInfo() { return _rom; }
	shared_ptr<IConsole> GetConsole() { return _console; }
	ConsoleType GetConsoleType() { return _type; }
	ConsoleRegion GetRegion() { return _console->GetRegion(); }
	uint32_t GetFrameCount() { return _console ? _console->GetFrameCount() : 0; }
	uint64_t GetMasterClock() { return _console->GetMasterClock(); }
	uint32_t GetMasterClockRate() { return _console->GetMasterClockRate(); }
	void GetScreenRotationOverride(uint32_t& rotation) {}

	// Seconds since 1970, as given, and going on with the console
	uint64_t GetTime();
	void SetTime(uint64_t seconds);

	void RegisterMemory(MemoryType type, void* memory, uint32_t size) { _memory[(int)type] = { memory, size }; }
	ConsoleMemoryInfo GetMemory(MemoryType type) { return _memory[(int)type]; }

	void ProcessEndOfFrame();
	void Reset() {}
	NoDebugger* InternalGetDebugger() { return nullptr; }
	NoGameClient* GetGameClient() { return &_client; }
	NoMovieManager* GetMovieManager() { return &_movies; }
	NoVideoRenderer* GetVideoRenderer() { return &_renderer; }
	void ReloadRom(bool forPowerCycle) {}
	bool LoadRom(VirtualFile romFile, VirtualFile patchFile) { return false; }
	bool IsRunning() { return _console != nullptr; }
	bool IsPaused() { return false; }
	bool IsRunAheadFrame() { return false; }
	bool IsEmulationThread() { return true; }
	EmulatorLock AcquireLock() { return {}; }
	void SuspendDebugger(bool release) {}

	__forceinline static constexpr bool IsDebugging() { return false; }
	void SetDebuggerDisabled(bool disabled) {}
	void BreakIfDebugging(CpuType sourceCpu, BreakSource source) {}
	void DebugLog(string log) {}
	void ProcessEvent(EventType type, std::optional<CpuType> cpuType = std::nullopt) {}
	template<CpuType cpuType> void AddDebugEvent(DebugEventType evtType) {}
	template<CpuType type> __forceinline void ProcessInstruction() {}
	template<CpuType type, uint8_t accessWidth = 1, MemoryAccessFlags flags = MemoryAccessFlags::None, typename T> __forceinline void ProcessMemoryRead(uint32_t addr, T& value, MemoryOperationType opType) {}
	template<CpuType type, uint8_t accessWidth = 1, MemoryAccessFlags flags = MemoryAccessFlags::None, typename T> __forceinline bool ProcessMemoryWrite(uint32_t addr, T& value, MemoryOperationType opType) { return true; }
	template<CpuType cpuType, MemoryType memType, MemoryOperationType opType, typename T> __forceinline void ProcessMemoryAccess(uint32_t addr, T value) {}
	template<CpuType type> __forceinline void ProcessIdleCycle() {}
	template<CpuType type> __forceinline void ProcessHaltedCpu() {}
	template<CpuType type, typename T> __forceinline void ProcessPpuRead(uint32_t addr, T& value, MemoryType memoryType, MemoryOperationType opType = MemoryOperationType::Read) {}
	template<CpuType type, typename T> __forceinline void ProcessPpuWrite(uint32_t addr, T& value, MemoryType memoryType) {}
	template<CpuType type> __forceinline void ProcessPpuCycle() {}
	template<CpuType type> void ProcessInterrupt(uint32_t originalPc, uint32_t currentPc, bool forNmi) {}

private:
	EmuSettings _settings;
	BatteryManager _battery;
	CheatManager _cheats;
	NotificationManager _notifications;
	RewindManager _rewind;
	SoundMixer _sound;
	VideoDecoder _video;
	RomInfo _rom;
	ConsoleType _type = {};
	ConsoleMemoryInfo _memory[DebugUtilities::GetMemoryTypeCount()] = {};
	NoGameClient _client;
	NoMovieManager _movies;
	NoVideoRenderer _renderer;
	uint64_t _time = 0, _timeClock = 0;
	shared_ptr<SystemActionManager> _actions;
	shared_ptr<IConsole> _console;
};
