#pragma once
#include "pch.h"
#include <map>

// What the cartridge keeps, by kind (".sav", ".rtc"...), in memory: the host has the file
class BatteryManager
{
public:
	void Initialize(string romName, bool setBatteryFlag = false) {}
	void SaveBattery(string extension, uint8_t* data, uint32_t length) { All[extension].assign(data, data + length); }
	vector<uint8_t> LoadBattery(string extension)
	{
		auto it = All.find(extension);
		return it == All.end() ? vector<uint8_t>() : it->second;
	}
	void LoadBattery(string extension, uint8_t* data, uint32_t length)
	{
		vector<uint8_t> all = LoadBattery(extension);
		if(!all.empty()) {
			memcpy(data, all.data(), std::min((uint32_t)all.size(), length));
		}
	}
	uint32_t GetBatteryFileSize(string extension) { return (uint32_t)LoadBattery(extension).size(); }

	std::map<string, vector<uint8_t>> All;
};
