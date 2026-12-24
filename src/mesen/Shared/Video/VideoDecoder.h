#pragma once
#include "pch.h"
#include "Shared/RenderedFrame.h"

// Keeps the last picture, as the console made it
class VideoDecoder
{
public:
	void UpdateFrame(RenderedFrame frame, bool sync, bool forRewind)
	{
		uint16_t* pixels = (uint16_t*)frame.FrameBuffer;
		Pixels.assign(pixels, pixels + frame.Width * frame.Height);
		Width = frame.Width;
		Height = frame.Height;
	}
	void WaitForAsyncFrameDecode() {}
	void ForceFilterUpdate() {}

	vector<uint16_t> Pixels;
	uint32_t Width = 0, Height = 0;
};
