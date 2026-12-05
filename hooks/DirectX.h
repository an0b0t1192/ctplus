#pragma once
#include "resources.h"
#ifndef __ANDROID__
#include "directx11.h"
#endif
#include <vector>
#include <unordered_map>
#include <imgui/imgui.h>

enum class ICON_TYPES {
	VENT_IN,
	VENT_OUT,
	KILL,
	REPORT,
	TASK,
	PLAYER,
	CROSS,
	DEAD,
	PLAY,
	PAUSE,
	PLAYERVISOR
};

struct MapTexture {
	D3D11Image mapImage;
	float x_offset;
	float y_offset;
	float scale;
};

struct IconTexture {
	D3D11Image iconImage;
	float scale;
};

extern std::vector<MapTexture> maps;
extern std::unordered_map<ICON_TYPES, IconTexture> icons;

#ifdef __ANDROID__
void* Android_GetEglSwapBuffersTarget();
void** Android_GetEglSwapBuffersOriginalPtr();
void* Android_GetEglSwapBuffersDetour();
void* Android_GetEglSwapBuffersWithDamageTarget();
void** Android_GetEglSwapBuffersWithDamageOriginalPtr();
void* Android_GetEglSwapBuffersWithDamageDetour();
#else
extern D3D_PRESENT_FUNCTION oPresent;
HRESULT __stdcall dPresent(IDXGISwapChain* __this, UINT SyncInterval, UINT Flags);
#endif

namespace DirectX {
	extern HWND window;
	extern HANDLE hRenderSemaphore;
	void Shutdown();
	ImVec2 GetWindowSize(bool fullScreenCheck = false);
}