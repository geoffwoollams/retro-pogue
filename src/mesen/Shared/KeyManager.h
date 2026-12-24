#pragma once
#include "pch.h"
#include "Shared/Interfaces/IKeyManager.h"

class Emulator;

// The keys are what is held on the host's controllers in this frame
class KeyManager
{
public:
	static constexpr uint16_t Key(int port, int button) { return (uint16_t)(1 + port * 32 + button); }

	static void RefreshKeyState() {}
	static bool IsKeyPressed(uint16_t keyCode) { return keyCode && keyCode <= 8 * 32 && (Held[(keyCode - 1) / 32] >> ((keyCode - 1) % 32) & 1); }
	static optional<int16_t> GetAxisPosition(uint16_t keyCode) { return std::nullopt; }
	static bool IsMouseButtonPressed(MouseButton button) { return false; }
	static vector<uint16_t> GetPressedKeys() { return {}; }
	static string GetKeyName(uint16_t keyCode) { return ""; }
	static uint16_t GetKeyCode(string keyName) { return 0; }
	static MouseMovement GetMouseMovement(Emulator* emu, uint32_t mouseSensitivity) { return Movement; }
	static MousePosition GetMousePosition() { return Position; }
	static void SetForceFeedback(uint16_t magnitude) { SetForceFeedback(magnitude, magnitude); }
	static void SetForceFeedback(uint16_t magnitudeRight, uint16_t magnitudeLeft) { Weak = magnitudeRight, Strong = magnitudeLeft; }

	static inline uint32_t Held[8] = {};
	static inline MouseMovement Movement = {};
	static inline MousePosition Position = {};
	static inline uint16_t Strong = 0, Weak = 0;
};
