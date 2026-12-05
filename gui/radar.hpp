#pragma once

namespace Radar
{
	void Init();
	void Render();
#ifdef __ANDROID__
	void UpdateSnapshot();
#endif
}