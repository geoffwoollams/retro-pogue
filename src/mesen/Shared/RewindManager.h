#pragma once

class RewindManager
{
public:
	__forceinline static constexpr bool IsRewinding() { return false; }
};
