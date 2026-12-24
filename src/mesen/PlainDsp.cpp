#include "pch.h"
#include "SNES/PlainDsp.h"
#include "SNES/BaseCartridge.h"
#include "SNES/MemoryMappings.h"
#include "SNES/SnesConsole.h"
#include "SNES/SnesMemoryManager.h"
#include "Shared/BatteryManager.h"
#include "Shared/Emulator.h"
#include "Utilities/Serializer.h"
#include "sfc/chips.hpp"

namespace
{
	// There is one of each chip in bsnes. Whose they are now: another's contents are put aside
	PlainDsp* s_owner = nullptr;
}

PlainDsp* PlainDsp::Make(CoprocessorType type, SnesConsole* console)
{
	switch(type) {
		case CoprocessorType::DSP1:
		case CoprocessorType::DSP1B:
		case CoprocessorType::DSP2:
		case CoprocessorType::DSP4:
		case CoprocessorType::ST010: return new PlainDsp(type, console);
		default: return nullptr;
	}
}

PlainDsp::PlainDsp(CoprocessorType type, SnesConsole* console) : _emu(console->GetEmulator()), _type(type)
{
	MemoryMappings* mm = console->GetMemoryManager()->GetMemoryMappings();
	if(type == CoprocessorType::ST010) {
		mm->RegisterHandler(0x68, 0x6F, 0x0000, 0x0FFF, this);
		mm->RegisterHandler(0xE8, 0xEF, 0x0000, 0x0FFF, this);
	} else if(console->GetCartridge()->GetCartFlags() & CartFlags::LoRom) {
		_registerMask = 0x4000;
		mm->RegisterHandler(0x30, 0x3F, 0x8000, 0xFFFF, this);
		mm->RegisterHandler(0xB0, 0xBF, 0x8000, 0xFFFF, this);
		mm->RegisterHandler(0x60, 0x6F, 0x0000, 0x7FFF, this);
		mm->RegisterHandler(0xE0, 0xEF, 0x0000, 0x7FFF, this);
	} else {
		_registerMask = 0x1000;
		mm->RegisterHandler(0x00, 0x1F, 0x6000, 0x7FFF, this);
		mm->RegisterHandler(0x80, 0x9F, 0x6000, 0x7FFF, this);
	}
	Reset();
}

PlainDsp::~PlainDsp()
{
	if(s_owner == this) {
		s_owner = nullptr;
	}
}

void PlainDsp::Move(bool out)
{
	if(out) {
		_contents.clear();
	}
	SuperFamicom::serializer s { _contents, out };
	switch(_type) {
		case CoprocessorType::DSP2: SuperFamicom::dsp2.serialize(s); break;
		case CoprocessorType::DSP4: SuperFamicom::dsp4.serialize(s); break;
		case CoprocessorType::ST010: SuperFamicom::st0010.serialize(s); break;
		default: SuperFamicom::dsp1.serialize(s); break;
	}
}

void PlainDsp::Take()
{
	if(s_owner == this) {
		return;
	}
	if(s_owner) {
		s_owner->Move(true);
	}
	s_owner = this;
	if(!_contents.empty()) {
		Move(false);
	}
}

void PlainDsp::Reset()
{
	Take();
	switch(_type) {
		case CoprocessorType::DSP2: SuperFamicom::dsp2.power(); break;
		case CoprocessorType::DSP4: SuperFamicom::dsp4.power(); break;
		case CoprocessorType::ST010: SuperFamicom::st0010.power(); break;
		default: SuperFamicom::dsp1.power(); break;
	}
}

void PlainDsp::Serialize(Serializer& s)
{
	Take();
	Move(true);
	size_t size = _contents.size();
	SVVector(_contents);
	if(!s.IsSaving()) {
		_contents.resize(size);
		Move(false);
	}
}

void PlainDsp::LoadBattery()
{
	if(_type == CoprocessorType::ST010) {
		Take();
		_emu->GetBatteryManager()->LoadBattery(".srm", SuperFamicom::st0010.ram, sizeof(SuperFamicom::st0010.ram));
	}
}

void PlainDsp::SaveBattery()
{
	if(_type == CoprocessorType::ST010) {
		Take();
		_emu->GetBatteryManager()->SaveBattery(".srm", SuperFamicom::st0010.ram, sizeof(SuperFamicom::st0010.ram));
	}
}

uint8_t PlainDsp::Read(uint32_t addr)
{
	Take();
	uint32_t second = addr & _registerMask ? 1 : 0;
	switch(_type) {
		case CoprocessorType::DSP2: return SuperFamicom::dsp2.read(second, 0);
		case CoprocessorType::DSP4: return SuperFamicom::dsp4.read(second, 0);
		case CoprocessorType::ST010: return SuperFamicom::st0010.read(addr, 0);
		default: return SuperFamicom::dsp1.read(second, 0);
	}
}

void PlainDsp::Write(uint32_t addr, uint8_t value)
{
	Take();
	uint32_t second = addr & _registerMask ? 1 : 0;
	switch(_type) {
		case CoprocessorType::DSP2: SuperFamicom::dsp2.write(second, value); break;
		case CoprocessorType::DSP4: SuperFamicom::dsp4.write(second, value); break;
		case CoprocessorType::ST010: SuperFamicom::st0010.write(addr, value); break;
		default: SuperFamicom::dsp1.write(second, value); break;
	}
}
