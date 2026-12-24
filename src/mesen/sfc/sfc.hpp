// In place of bsnes' own: what its DSP chips need of it
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <vector>

namespace SuperFamicom
{
	typedef unsigned int uint;
	typedef int8_t int8;
	typedef int16_t int16;
	typedef int32_t int32;
	typedef int64_t int64;
	typedef uint8_t uint8;
	typedef uint16_t uint16;
	typedef uint32_t uint32;
	typedef uint64_t uint64;

	// Writes all there is one after the other, or reads it
	struct serializer
	{
		std::vector<uint8_t>& data;
		bool saving;
		size_t at = 0;

		template<typename T> void integer(T& value)
		{
			static_assert(std::is_arithmetic_v<T>);
			bytes(&value, sizeof value);
		}
		template<typename T, size_t N> void array(T (&values)[N])
		{
			if constexpr(std::is_array_v<T>) {
				for(T& each : values) array(each);
			} else {
				bytes(values, sizeof values);
			}
		}
		void bytes(void* value, size_t size)
		{
			if(saving) data.insert(data.end(), (uint8_t*)value, (uint8_t*)value + size);
			else if(at + size <= data.size()) memcpy(value, data.data() + at, size);
			at += size;
		}
	};
}
