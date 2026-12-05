#include "pch-il2cpp.h"
#include "il2cpp-init.h"

#define DO_API(r, n, p) r (*n) p
#include "il2cpp-api-functions.h"
#undef DO_API

#define DO_APP_FUNC(r, n, p, s) r (*n) p
namespace app {
	#include "il2cpp-functions.h"
}
#undef DO_APP_FUNC

#define DO_APP_CLASS(n, s) n ## __Class* n ## __TypeInfo
namespace app {
	#include "il2cpp-classes.h"
}
#undef DO_APP_CLASS

void init_il2cpp()
{
#ifdef __ANDROID__
	void* moduleHandle = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD);
	if (!moduleHandle) {
		moduleHandle = dlopen("libil2cpp.so", RTLD_LAZY);
	}

	#define DO_API(r, n, p) n = (r (*) p)(dlsym(moduleHandle, #n))
	#include "il2cpp-api-functions.h"
	#undef DO_API
#else
	HMODULE moduleHandle = GetModuleHandleW(L"GameAssembly.dll");

	#define DO_API(r, n, p) n = (r (*) p)(GetProcAddress(moduleHandle, #n))
	#include "il2cpp-api-functions.h"
	#undef DO_API
#endif

	using namespace app;

	#define DO_APP_FUNC(r, n, p, s) n = reinterpret_cast<decltype(n)>(get_method(s))
	#include "il2cpp-functions.h"
	#undef DO_APP_FUNC

	#define DO_APP_CLASS(n, s) n ## __TypeInfo = reinterpret_cast<decltype(n ## __TypeInfo)>(get_class(s))
	#include "il2cpp-classes.h"
	#undef DO_APP_CLASS

#ifdef __ANDROID__
	static_assert(offsetof(PlayerControl, fields._.OwnerId) == 0x30, "PlayerControl.OwnerId offset mismatch");
	static_assert(offsetof(PlayerControl, fields.PlayerId) == 0x35, "PlayerControl.PlayerId offset mismatch");
	static_assert(offsetof(PlayerControl, fields.FriendCode) == 0x38, "PlayerControl.FriendCode offset mismatch");
	static_assert(offsetof(PlayerControl, fields.cosmetics) == 0x50, "PlayerControl.cosmetics offset mismatch");
	static_assert(offsetof(PlayerControl, fields.MyPhysics) == 0xd0, "PlayerControl.MyPhysics offset mismatch");
	static_assert(offsetof(PlayerControl, fields.NetTransform) == 0xd8, "PlayerControl.NetTransform offset mismatch");
	static_assert(offsetof(PlayerControl, fields.notRealPlayer) == 0x111, "PlayerControl.notRealPlayer offset mismatch");
	static_assert(offsetof(NetworkedPlayerInfo, fields.PlayerId) == 0x35, "NetworkedPlayerInfo.PlayerId offset mismatch");
	static_assert(offsetof(NetworkedPlayerInfo, fields.ClientId) == 0x38, "NetworkedPlayerInfo.ClientId offset mismatch");
	static_assert(offsetof(NetworkedPlayerInfo, fields.Disconnected) == 0x64, "NetworkedPlayerInfo.Disconnected offset mismatch");
	static_assert(offsetof(NetworkedPlayerInfo, fields.Role) == 0x68, "NetworkedPlayerInfo.Role offset mismatch");
	static_assert(offsetof(NetworkedPlayerInfo, fields.IsDead) == 0x78, "NetworkedPlayerInfo.IsDead offset mismatch");
	static_assert(offsetof(NetworkedPlayerInfo, fields._object) == 0x80, "NetworkedPlayerInfo._object offset mismatch");
#endif
}