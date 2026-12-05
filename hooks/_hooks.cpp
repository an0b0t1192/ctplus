#include "pch-il2cpp.h"
#include "_hooks.h"
#ifdef __ANDROID__
#include "detours_android.h"
#include "android/backend/android_input.h"
#include <dlfcn.h>
#include <ctime>
#else
#include "detours/detours.h"
#include "SignatureScan.hpp"
#endif
#include "DirectX.h"
#include <iostream>
#include "main.h"
#include "game.h"

using namespace Game;

bool HookFunction(PVOID* ppPointer, PVOID pDetour, const char* functionName) {
	if (const auto error = DetourAttach(ppPointer, pDetour); error != NO_ERROR) {
		STREAM_ERROR("Failed to hook " << functionName << ", error " << error);
		if (error == ERROR_INVALID_HANDLE) {
			MessageBox(NULL,
				L"SickoMenu failed to hook a function with an invalid handle!\nThis may be caused by a version of Among Us not supported by SickoMenu.\n\nPlease don\'t post \"Please update\" stuff in the Issues section of the GitHub repository or on our bug reports forum on Discord. That\'s not an issue. It always gets updated, just be patient. Day of launch updates are a privilege, not an expectation.",
				L"SickoMenu", MB_ICONERROR);
		}
		return false;
	}
	//std::cout << "Hooked " << functionName << std::endl;
	return true;
}

#ifdef __ANDROID__
#define HOOKFUNC(n) if (n != nullptr) { HookFunction(&(PVOID&)n, reinterpret_cast<PVOID>(d ## n), #n); }
static void (*oAndroidClient_Authenticate)(void* __this, bool silent, void* callback, MethodInfo* method) = nullptr;
static void dAndroidClient_Authenticate(void* __this, bool silent, void* callback, MethodInfo* method) {
	LOG_INFO("Blocked GooglePlayGames.Android.AndroidClient::Authenticate");
	return;
}

static void (*oVirtualJoystick_Update)(void* __this, MethodInfo* method) = nullptr;
static const MethodInfo* g_vjGetDeltaL = nullptr;
static const MethodInfo* g_vjSetDeltaL = nullptr;
static FieldInfo* g_vjDeltaLField = nullptr;

static void HandleVirtualJoystickCapture(void* __this) {
	if (!__this) return;
	if ((State.FreeCam || State.ControlPet) && !State.PanicMode) {
		app::Vector2 delta = { 0.f, 0.f };
		if (g_vjGetDeltaL && g_vjGetDeltaL->methodPointer) {
			using GetDeltaLFn = app::Vector2(*)(void*, const MethodInfo*);
			delta = reinterpret_cast<GetDeltaLFn>(g_vjGetDeltaL->methodPointer)(__this, g_vjGetDeltaL);
		} else if (g_vjDeltaLField) {
			il2cpp_field_get_value((Il2CppObject*)__this, g_vjDeltaLField, &delta);
		}
		State.FreecamJoystickDelta = delta;

		app::Vector2 zero = { 0.f, 0.f };
		if (g_vjSetDeltaL && g_vjSetDeltaL->methodPointer) {
			using SetDeltaLFn = void(*)(void*, app::Vector2, const MethodInfo*);
			reinterpret_cast<SetDeltaLFn>(g_vjSetDeltaL->methodPointer)(__this, zero, g_vjSetDeltaL);
		} else if (g_vjDeltaLField) {
			il2cpp_field_set_value((Il2CppObject*)__this, g_vjDeltaLField, &zero);
		}
	} else {
		State.FreecamJoystickDelta = { 0.f, 0.f };
	}
}

static void dVirtualJoystick_Update(void* __this, MethodInfo* method) {
	if (oVirtualJoystick_Update) {
		oVirtualJoystick_Update(__this, method);
	}
	HandleVirtualJoystickCapture(__this);
}

struct EOS_Connect_Credentials_Native {
	int32_t ApiVersion;
	const char* Token;
	int32_t Type;
};

struct EOS_Connect_UserLoginInfo_Native {
	int32_t ApiVersion;
	const char* DisplayName;
	const char* NsaIdToken;
};

struct EOS_Connect_LoginOptions_Native {
	int32_t ApiVersion;
	const EOS_Connect_Credentials_Native* Credentials;
	const void* UserLoginInfo;
};

struct EOS_Connect_LoginCallbackInfo_Native {
	int32_t ResultCode;
	void* ClientData;
	void* LocalUserId;
	void* ContinuanceToken;
};

typedef void (*EOS_Connect_OnLoginCallback_Native)(const EOS_Connect_LoginCallbackInfo_Native* Data);
typedef void (*EOS_Connect_Login_Native)(void* Handle, const EOS_Connect_LoginOptions_Native* Options, void* ClientData, EOS_Connect_OnLoginCallback_Native CompletionDelegate);

struct EOS_Connect_CreateUserOptions_Native {
	int32_t ApiVersion;
	void* ContinuanceToken;
};

struct EOS_Connect_CreateUserCallbackInfo_Native {
	int32_t ResultCode;
	void* ClientData;
	void* LocalUserId;
};

typedef void (*EOS_Connect_OnCreateUserCallback_Native)(const EOS_Connect_CreateUserCallbackInfo_Native* Data);
typedef void (*EOS_Connect_CreateUser_Native)(void* Handle, const EOS_Connect_CreateUserOptions_Native* Options, void* ClientData, EOS_Connect_OnCreateUserCallback_Native CompletionDelegate);

static EOS_Connect_Login_Native oEOS_Connect_Login = nullptr;
static EOS_Connect_CreateUser_Native g_eosConnectCreateUser = nullptr;
static void* g_lastConnectHandle = nullptr;
static EOS_Connect_OnLoginCallback_Native g_origEosLoginCb = nullptr;
static bool g_retriedMicroGLogin = false;

static std::string DecodeJwtPayload(const std::string& jwt) {
	auto firstDot = jwt.find('.');
	if (firstDot == std::string::npos) return "";
	auto secondDot = jwt.find('.', firstDot + 1);
	if (secondDot == std::string::npos || secondDot <= firstDot + 1) return "";

	std::string b64 = jwt.substr(firstDot + 1, secondDot - firstDot - 1);
	static const int8_t kDec[256] = {
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,62,-1,63,
		52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
		-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
		15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,63,
		-1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
		41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
		-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
	};
	std::string decoded;
	decoded.reserve((b64.size() * 3) / 4);
	int val = 0, valb = -8;
	for (unsigned char c : b64) {
		int d = kDec[c];
		if (d < 0) continue;
		val = (val << 6) + d;
		valb += 6;
		if (valb >= 0) {
			decoded.push_back(static_cast<char>((val >> valb) & 0xFF));
			valb -= 8;
		}
	}
	return decoded;
}

static bool IsGoogleJwtToken(const std::string& jwt) {
	std::string decoded = DecodeJwtPayload(jwt);
	return decoded.find("accounts.google.com") != std::string::npos;
}

static int64_t GetJwtExpiryEpoch(const std::string& jwt) {
	std::string decoded = DecodeJwtPayload(jwt);
	if (decoded.empty()) return 0;
	size_t pos = decoded.find("\"exp\"");
	if (pos == std::string::npos) return 0;
	pos = decoded.find(':', pos + 5);
	if (pos == std::string::npos) return 0;
	++pos;
	while (pos < decoded.size() && (decoded[pos] == ' ' || decoded[pos] == '\t')) ++pos;
	int64_t expVal = 0;
	bool hasDigits = false;
	while (pos < decoded.size() && decoded[pos] >= '0' && decoded[pos] <= '9') {
		expVal = expVal * 10 + (decoded[pos] - '0');
		hasDigits = true;
		++pos;
	}
	return hasDigits ? expVal : 0;
}

static bool IsJwtExpiringSoon(const std::string& jwt, int64_t marginSeconds) {
	int64_t exp = GetJwtExpiryEpoch(jwt);
	if (exp <= 0) return true;
	int64_t now = static_cast<int64_t>(std::time(nullptr));
	return (now + marginSeconds) >= exp;
}

static int32_t GetEosGoogleIdTokenCredType();

static void dEOS_Connect_OnCreateUserCallback(const EOS_Connect_CreateUserCallbackInfo_Native* Data) {
	if (Data) {
		LOG_INFO("EOS_Connect_CreateUser callback: ResultCode=" + std::to_string(Data->ResultCode)
			+ " LocalUserId=" + (Data->LocalUserId ? "OK" : "NULL"));
		if (g_origEosLoginCb) {
			EOS_Connect_LoginCallbackInfo_Native synthetic {};
			synthetic.ResultCode = Data->ResultCode;
			synthetic.ClientData = Data->ClientData;
			synthetic.LocalUserId = Data->LocalUserId;
			synthetic.ContinuanceToken = nullptr;
			g_origEosLoginCb(&synthetic);
		}
	}
}

static void dEOS_Connect_OnLoginCallback(const EOS_Connect_LoginCallbackInfo_Native* Data) {
	if (Data) {
		LOG_INFO("EOS_Connect_Login callback: ResultCode=" + std::to_string(Data->ResultCode)
			+ " LocalUserId=" + (Data->LocalUserId ? "OK" : "NULL")
			+ " ContinuanceToken=" + (Data->ContinuanceToken ? "YES" : "NO"));
		if (Data->ResultCode == 0) {
			g_retriedMicroGLogin = false;
		}
		// EOS_InvalidUser == 3: new Google / Itch.io account with no EOS PUID yet -> auto-create EOS user
		if (Data->ResultCode == 3 && Data->ContinuanceToken != nullptr && g_eosConnectCreateUser != nullptr && g_lastConnectHandle != nullptr) {
			LOG_INFO("New external account detected -> calling EOS_Connect_CreateUser automatically");
			EOS_Connect_CreateUserOptions_Native createOpts {};
			createOpts.ApiVersion = 1; // EOS_CONNECT_CREATEUSER_API_LATEST
			createOpts.ContinuanceToken = Data->ContinuanceToken;
			g_eosConnectCreateUser(g_lastConnectHandle, &createOpts, Data->ClientData, dEOS_Connect_OnCreateUserCallback);
			return;
		}
		// If EOS rejected a stale Google ID token while using microG, force-refresh from microG and retry once
		if (Data->ResultCode != 0 && State.UseMicroGLogin && !g_retriedMicroGLogin
			&& g_lastConnectHandle != nullptr && oEOS_Connect_Login != nullptr) {
			g_retriedMicroGLogin = true;
			LOG_INFO("EOS_Connect_Login failed with code " + std::to_string(Data->ResultCode)
				+ " -> force-refreshing Google ID token via microG and retrying");
			std::string email, err;
			std::string freshToken = AndroidInput::FetchMicroGIdToken(true, &email, &err);
			if (!freshToken.empty()) {
				State.ItchioToken = freshToken;
				if (!email.empty()) State.MicroGAccountEmail = email;
				State.Save();

				EOS_Connect_Credentials_Native retryCreds {};
				retryCreds.ApiVersion = 1;
				retryCreds.Token = State.ItchioToken.c_str();
				retryCreds.Type = GetEosGoogleIdTokenCredType();

				EOS_Connect_UserLoginInfo_Native retryUserInfo {};
				retryUserInfo.ApiVersion = 2;
				retryUserInfo.DisplayName = "Player";
				retryUserInfo.NsaIdToken = nullptr;

				EOS_Connect_LoginOptions_Native retryOpts {};
				retryOpts.ApiVersion = 2;
				retryOpts.Credentials = &retryCreds;
				retryOpts.UserLoginInfo = &retryUserInfo;

				oEOS_Connect_Login(g_lastConnectHandle, &retryOpts, Data->ClientData, dEOS_Connect_OnLoginCallback);
				return;
			} else {
				LOG_ERROR("microG force-refresh failed during retry: " + err);
			}
		}
	}
	if (g_origEosLoginCb) {
		g_origEosLoginCb(Data);
	}
}

static int32_t GetEosGoogleIdTokenCredType() {
	static int32_t s_cached = -1;
	if (s_cached >= 0) return s_cached;
	s_cached = 12; // EOS_ECT_GOOGLE_ID_TOKEN default in EOS SDK
	auto* domain = il2cpp_domain_get();
	if (domain) {
		auto* asmEos = il2cpp_domain_assembly_open(domain, "Assembly-CSharp");
		auto* cls = (asmEos && asmEos->image)
			? il2cpp_class_from_name(asmEos->image, "Epic.OnlineServices", "ExternalCredentialType")
			: nullptr;
		if (!cls) {
			auto* asm2 = il2cpp_domain_assembly_open(domain, "Epic.OnlineServices");
			if (asm2 && asm2->image) {
				cls = il2cpp_class_from_name(asm2->image, "Epic.OnlineServices", "ExternalCredentialType");
			}
		}
		if (cls) {
			FieldInfo* f = il2cpp_class_get_field_from_name(cls, "GoogleIdToken");
			if (f) {
				int32_t v = 12;
				il2cpp_field_static_get_value(f, &v);
				s_cached = v;
			}
		}
	}
	return s_cached;
}

static void dEOS_Connect_Login(void* Handle, const EOS_Connect_LoginOptions_Native* Options, void* ClientData, EOS_Connect_OnLoginCallback_Native CompletionDelegate) {
	g_lastConnectHandle = Handle;
	if (Options && Options->Credentials) {
		LOG_INFO("EOS_Connect_Login intercepted: origType=" + std::to_string(Options->Credentials->Type)
			+ " hasToken=" + (State.ItchioToken.empty() ? "NO" : "YES")
			+ " microG=" + (State.UseMicroGLogin ? "YES" : "NO"));

		// Permanent microG Google login: auto-mint or refresh Google ID token whenever missing or within 5 min of 1-hour expiry
		if (State.UseMicroGLogin && (State.ItchioToken.empty() || IsJwtExpiringSoon(State.ItchioToken, 300))) {
			bool forceRefresh = !State.ItchioToken.empty();
			LOG_INFO("Fetching fresh Google ID Token from microG before EOS_Connect_Login (forceRefresh="
				+ std::string(forceRefresh ? "true" : "false") + ")");
			std::string email, err;
			std::string freshToken = AndroidInput::FetchMicroGIdToken(forceRefresh, &email, &err);
			if (!freshToken.empty()) {
				State.ItchioToken = freshToken;
				if (!email.empty()) State.MicroGAccountEmail = email;
				State.Save();
				LOG_INFO("Obtained fresh Google ID Token from microG (len=" + std::to_string(freshToken.size()) + ")");
			} else {
				LOG_ERROR("Failed to fetch Google ID Token from microG: " + err);
			}
		}

		if (!State.ItchioToken.empty()) {
			size_t dotCount = 0;
			for (char c : State.ItchioToken) {
				if (c == '.') ++dotCount;
			}
			// EOS_ECT_GOOGLE_ID_TOKEN = 12, EOS_ECT_ITCHIO_JWT = 14, EOS_ECT_ITCHIO_KEY = 15
			int32_t credType = 15;
			if (dotCount == 2) {
				credType = IsGoogleJwtToken(State.ItchioToken) ? GetEosGoogleIdTokenCredType() : 14;
			}
			EOS_Connect_Credentials_Native modCreds = *Options->Credentials;
			modCreds.Token = State.ItchioToken.c_str();
			modCreds.Type = credType;

			EOS_Connect_LoginOptions_Native modOptions = *Options;
			modOptions.Credentials = &modCreds;

			EOS_Connect_UserLoginInfo_Native fallbackLoginInfo {};
			if (credType == GetEosGoogleIdTokenCredType()) {
				// EOS requires non-null UserLoginInfo for Google ID Token login
				if (Options->UserLoginInfo != nullptr) {
					modOptions.UserLoginInfo = Options->UserLoginInfo;
				} else {
					fallbackLoginInfo.ApiVersion = 2; // EOS_CONNECT_USERLOGININFO_API_LATEST
					fallbackLoginInfo.DisplayName = "Player";
					fallbackLoginInfo.NsaIdToken = nullptr;
					modOptions.UserLoginInfo = &fallbackLoginInfo;
				}
			} else {
				// Itch.io credentials require UserLoginInfo == nullptr
				modOptions.UserLoginInfo = nullptr;
			}

			g_origEosLoginCb = CompletionDelegate;
			LOG_INFO("Injecting OAuth/Account token into EOS_Connect_Login (type=" + std::to_string(credType) + ")");
			oEOS_Connect_Login(Handle, &modOptions, ClientData, dEOS_Connect_OnLoginCallback);
			return;
		}
	}
	oEOS_Connect_Login(Handle, Options, ClientData, CompletionDelegate);
}
#else
#define HOOKFUNC(n) if (!HookFunction(&(PVOID&)n, reinterpret_cast<PVOID>(d ## n), #n)) return;
#endif

bool UnhookFunction(PVOID* ppPointer, PVOID pDetour, const char* functionName) {
	if (const auto error = DetourDetach(ppPointer, pDetour); error != NO_ERROR) {
		STREAM_ERROR("Failed to unhook " << functionName << ", error " << error);
		return false;
	}
	//std::cout << "Unhooked " << functionName << std::endl;
	return true;
}

#define UNHOOKFUNC(n) if (!UnhookFunction(&(PVOID&)n, reinterpret_cast<PVOID>(d ## n), #n)) return;

void DetourInitilization() {
	DetourTransactionBegin();
	DetourUpdateThread(GetCurrentThread());

#ifdef __ANDROID__
	if (Android_GetEglSwapBuffersTarget()) {
		HookFunction(Android_GetEglSwapBuffersOriginalPtr(), Android_GetEglSwapBuffersDetour(), "eglSwapBuffers");
	} else {
		LOG_ERROR("Unable to retrieve eglSwapBuffers from libEGL.so");
	}
	if (Android_GetEglSwapBuffersWithDamageTarget()) {
		HookFunction(Android_GetEglSwapBuffersWithDamageOriginalPtr(), Android_GetEglSwapBuffersWithDamageDetour(), "eglSwapBuffersWithDamageKHR");
	}
#else
	directx11 d3d11 = directx11();
	if (!d3d11.presentFunction) {
		LOG_ERROR("Unable to retrieve IDXGISwapChain::Present method");
		return;
	}
	else {
		// Attempting to hook the Steam overlay
		/*do {
			if (oPresent)
				break;
			HMODULE hModule = GetModuleHandleA("GameOverlayRenderer.dll");
			if (!hModule)
				break;
			oPresent = SignatureScan<D3D_PRESENT_FUNCTION>("55 8B EC 53 8B 5D ? F6 C3 01 74 ? 53 FF 75 ? FF 75 ? FF 15 ? ? ? ? 5B 5D C2", hModule);
			if (oPresent)
				break;
			if (MessageBox(NULL,
				L"Failed to hook the Steam overlay D3DPresent function.\nThis may cause the menu to be visible to streaming applications.  Do you wish to continue?",
				L"Error",
				MB_YESNO | MB_ICONWARNING) == IDNO)
			{
#ifndef _VERSION
				SetEvent(hUnloadEvent); //Might as well unload the DLL if we're not going to render anything
#endif
				return;
			}
			LOG_ERROR("Failed to hook the Steam overlay D3DPresent function. This may cause the menu to be visible to streaming applications.");
			//move to logs so user doesn't get a popup every time
			//oPresent = d3d11.presentFunction;
		} while (0);*/
		// Attempting to hook the Epic overlay
		/*do {
			if (oPresent)
				break;
			HMODULE hModule = GetModuleHandleA("EOSOVH-Win32-Shipping.dll");
			if (!hModule)
				break;
			oPresent = SignatureScan<D3D_PRESENT_FUNCTION>("56 8B 74 24 08 8D 44 24 08 6A 01 56 50 E8 ? ? ? ? 83 C4 0C 83 7C 24 ? ? 74 1C 8D 44 24 08 56 50 E8 ? ? ? ? 8B 44 24 10 83 C4 08 85 C0 74 06 8B 08 50 FF 51 08 FF 74 24 10 A1 ? ? ? ? FF 74 24 10 56 FF D0 5E C2 0C 00", hModule);
			if (oPresent)
				break;
			if (MessageBox(NULL,
				L"Failed to hook the Epic overlay D3DPresent function.\nThis may cause the menu to be visible to streaming applications.  Do you wish to continue?",
				L"Error",
				MB_YESNO | MB_ICONWARNING) == IDNO)
			{
#ifndef _VERSION
				SetEvent(hUnloadEvent); //Might as well unload the DLL if we're not going to render anything
#endif
				return;
			}
			LOG_ERROR("Failed to hook the Epic overlay D3DPresent function. This may cause the menu to be visible to streaming applications.");
			//move to logs so user doesn't get a popup every time
			//oPresent = d3d11.presentFunction;
		} while (0);*/
		if (!oPresent)
			oPresent = d3d11.presentFunction;
	}
#endif

	HOOKFUNC(SceneManager_Internal_ActiveSceneChanged);
	HOOKFUNC(PlayerControl_FixedUpdate);
	HOOKFUNC(PlayerControl_get_CanMove);
	HOOKFUNC(PlayerControl_RpcSyncSettings);
	HOOKFUNC(PlayerControl_Shapeshift);
	HOOKFUNC(PlayerControl_CmdCheckShapeshift);
	HOOKFUNC(PlayerControl_CmdCheckRevertShapeshift);
	HOOKFUNC(PlayerControl_ProtectPlayer);
	HOOKFUNC(MeetingHud_Update);
	HOOKFUNC(MeetingHud_PopulateResults);
	HOOKFUNC(ShipStatus_CalculateLightRadius);
	HOOKFUNC(AirshipStatus_CalculateLightRadius);
	HOOKFUNC(ShipStatus_OnEnable);
	HOOKFUNC(PolusShipStatus_OnEnable);
	HOOKFUNC(AirshipStatus_OnEnable);
	HOOKFUNC(FungleShipStatus_OnEnable);
	HOOKFUNC(SabotageSystemType_SetInitialSabotageCooldown);
	HOOKFUNC(Vent_CanUse);
	HOOKFUNC(Vent_EnterVent);
	HOOKFUNC(Vent_ExitVent);
	//HOOKFUNC(PlayerBanData_get_IsBanned);
	HOOKFUNC(PlayerBanData_get_BanMinutesLeft);
	//HOOKFUNC(PlayerBanData_get_BanPoints);
	HOOKFUNC(AutoOpenDoor_DoUpdate);
	HOOKFUNC(ChatBubble_SetName);
	HOOKFUNC(ChatController_AddChat);
	HOOKFUNC(ChatController_SetVisible);
	HOOKFUNC(GameStartManager_Update);
	HOOKFUNC(HudManager_Update);
	HOOKFUNC(Camera_ScreenToWorldPoint);
	HOOKFUNC(KeyboardJoystick_Update);
	HOOKFUNC(ScreenJoystick_FixedUpdate);
	HOOKFUNC(PlainDoor_SetDoorway);
	HOOKFUNC(PlayerControl_MurderPlayer);
	HOOKFUNC(PlayerControl_CmdCheckMurder);
	HOOKFUNC(PlayerControl_CheckMurder);
	HOOKFUNC(PlayerControl_CompleteTask);
	HOOKFUNC(PlayerControl_StartMeeting);
	HOOKFUNC(RoleManager_SelectRoles);
	//HOOKFUNC(RoleManager_AssignRolesForTeam);
	//HOOKFUNC(RoleManager_AssignRolesFromList);
	HOOKFUNC(PlayerControl_HandleRpc);
	HOOKFUNC(PlayerControl_RpcStartMeeting);
	HOOKFUNC(PlayerControl_CmdReportDeadBody);
	HOOKFUNC(PlayerControl_RpcSendChat);
	HOOKFUNC(Renderer_set_enabled);
	HOOKFUNC(MeetingHud_Awake);
	HOOKFUNC(MeetingHud_Close);
	HOOKFUNC(InnerNetClient_Update);
	HOOKFUNC(AmongUsClient_OnGameJoined);
	HOOKFUNC(PlayerControl_OnGameStart);
	HOOKFUNC(AmongUsClient_OnPlayerLeft);
	HOOKFUNC(AmongUsClient_OnPlayerJoined);
	HOOKFUNC(CustomNetworkTransform_SnapTo);
	HOOKFUNC(LobbyBehaviour_Start);
	HOOKFUNC(LobbyBehaviour_Update);
	HOOKFUNC(GameObject_SetActive);
	//HOOKFUNC(NoShadowBehaviour_LateUpdate);
	HOOKFUNC(FollowerCamera_Update);
	HOOKFUNC(DoorBreakerGame_Start);
	HOOKFUNC(DoorCardSwipeGame_Begin);
#ifndef __ANDROID__
	HOOKFUNC(Debug_Log);
	HOOKFUNC(Debug_LogError);
	HOOKFUNC(Debug_LogException);
	HOOKFUNC(Debug_LogWarning);
#endif
	HOOKFUNC(VersionShower_Start);
	HOOKFUNC(EOSManager_StartInitialLoginFlow);
	HOOKFUNC(EOSManager_BeginLoginFlowWithDeviceID);
	HOOKFUNC(EOSManager_LoginFromAccountTab);
	HOOKFUNC(EOSManager_InitializePlatformInterface);
	HOOKFUNC(EOSManager_IsFreechatAllowed);
	HOOKFUNC(EOSManager_IsAllowedOnline);
#ifdef __ANDROID__
	LOG_INFO(std::string("EOSManager_IsAllowedOnline ptr = ") + (EOSManager_IsAllowedOnline ? "OK" : "NULL"));
	{
		size_t asmCount = 0;
		const Il2CppAssembly** assemblies = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &asmCount);
		for (size_t i = 0; i < asmCount && !oAndroidClient_Authenticate; ++i) {
			const Il2CppImage* img = il2cpp_assembly_get_image(assemblies[i]);
			if (!img) continue;
			Il2CppClass* klass = il2cpp_class_from_name(img, "GooglePlayGames.Android", "AndroidClient");
			if (!klass) continue;
			void* iter = nullptr;
			while (const MethodInfo* m = il2cpp_class_get_methods(klass, &iter)) {
				if (m && m->name && strcmp(m->name, "Authenticate") == 0 && m->methodPointer) {
					oAndroidClient_Authenticate = reinterpret_cast<decltype(oAndroidClient_Authenticate)>(m->methodPointer);
					if (HookFunction(&(PVOID&)oAndroidClient_Authenticate, reinterpret_cast<PVOID>(dAndroidClient_Authenticate), "AndroidClient_Authenticate")) {
						LOG_INFO("Hooked GooglePlayGames.Android.AndroidClient::Authenticate");
					}
					break;
				}
			}
		}
	}
	// Hook VirtualJoystick (Update or FixedUpdate) on Android for Freecam joystick movement
	{
		Il2CppClass* vjKlass = get_class("Assembly-CSharp", "", "VirtualJoystick");
		if (vjKlass) {
			g_vjGetDeltaL = il2cpp_class_get_method_from_name(vjKlass, "get_DeltaL", 0);
			g_vjSetDeltaL = il2cpp_class_get_method_from_name(vjKlass, "set_DeltaL", 1);
			g_vjDeltaLField = il2cpp_class_get_field_from_name(vjKlass, "<DeltaL>k__BackingField");
			if (!g_vjDeltaLField) g_vjDeltaLField = il2cpp_class_get_field_from_name(vjKlass, "delta");
			const MethodInfo* upd = il2cpp_class_get_method_from_name(vjKlass, "FixedUpdate", 0);
			if (!upd) upd = il2cpp_class_get_method_from_name(vjKlass, "Update", 0);
			if (upd && upd->methodPointer) {
				oVirtualJoystick_Update = reinterpret_cast<decltype(oVirtualJoystick_Update)>(upd->methodPointer);
				if (HookFunction(&(PVOID&)oVirtualJoystick_Update, reinterpret_cast<PVOID>(dVirtualJoystick_Update), "VirtualJoystick_Update")) {
					LOG_INFO(std::string("Hooked VirtualJoystick::") + upd->name);
				}
			} else {
				LOG_ERROR("VirtualJoystick Update/FixedUpdate not found");
			}
		} else {
			LOG_ERROR("VirtualJoystick class not found");
		}
	}
	// Hook native EOS_Connect_Login in libEOSSDK.so for Itch.io token login
	{
		void* eosLib = dlopen("libEOSSDK.so", RTLD_NOW | RTLD_GLOBAL);
		if (eosLib) {
			void* createSym = dlsym(eosLib, "EOS_Connect_CreateUser");
			if (createSym) {
				g_eosConnectCreateUser = reinterpret_cast<EOS_Connect_CreateUser_Native>(createSym);
				LOG_INFO("Resolved libEOSSDK.so EOS_Connect_CreateUser");
			} else {
				LOG_ERROR("dlsym(EOS_Connect_CreateUser) returned NULL");
			}
			void* sym = dlsym(eosLib, "EOS_Connect_Login");
			if (sym) {
				oEOS_Connect_Login = reinterpret_cast<EOS_Connect_Login_Native>(sym);
				if (HookFunction(&(PVOID&)oEOS_Connect_Login, reinterpret_cast<PVOID>(dEOS_Connect_Login), "EOS_Connect_Login")) {
					LOG_INFO("Hooked libEOSSDK.so EOS_Connect_Login");
				}
			} else {
				LOG_ERROR("dlsym(EOS_Connect_Login) returned NULL");
			}
		} else {
			LOG_ERROR("dlopen(libEOSSDK.so) failed");
		}
	}
#endif
	HOOKFUNC(EOSManager_IsFriendsListAllowed);
	HOOKFUNC(ChatController_Update);
	HOOKFUNC(ChatController_SendFreeChat);
	HOOKFUNC(TextBoxTMP_IsCharAllowed);
	HOOKFUNC(TextBoxTMP_SetText);
	HOOKFUNC(ShipStatus_RpcUpdateSystem);
	HOOKFUNC(ShipStatus_RpcCloseDoorsOfType);
	HOOKFUNC(InnerNetClient_EnqueueDisconnect);
	HOOKFUNC(GameManager_RpcEndGame);
	HOOKFUNC(PlayerPhysics_FixedUpdate);
	HOOKFUNC(PlayerPurchasesData_GetPurchase);
	HOOKFUNC(PlayerControl_TurnOnProtection);
	HOOKFUNC(PlayerControl_RemoveProtection);
	HOOKFUNC(AmongUsClient_OnGameEnd);
	HOOKFUNC(InnerNetClient_DisconnectInternal);
	HOOKFUNC(LogicOptions_GetKillDistance);
	//HOOKFUNC(LogicOptions_GetTaskBarMode);
	HOOKFUNC(AccountManager_UpdateKidAccountDisplay);
	HOOKFUNC(PlayerStorageManager_OnReadPlayerPrefsComplete);
	HOOKFUNC(EOSManager_UpdatePermissionKeys);
	HOOKFUNC(EOSManager_Update);
	HOOKFUNC(EOSManager_get_ProductUserId);
	HOOKFUNC(ExileController_ReEnableGameplay);
	//HOOKFUNC(ActivityManager_UpdateActivity);
	HOOKFUNC(PingTracker_Update);
	HOOKFUNC(FriendsListUI_UpdateFriendCodeUI);
	HOOKFUNC(KillOverlay_ShowKillAnimation_1);
	HOOKFUNC(KillButton_SetTarget);
	HOOKFUNC(ImpostorRole_FindClosestTarget);
	HOOKFUNC(MushroomDoorSabotageMinigame_Begin);
	//HOOKFUNC(AmongUsClient_CoStartGameHost);
	HOOKFUNC(Console_CanUse);
	HOOKFUNC(Ladder_SetDestinationCooldown);
	HOOKFUNC(ZiplineConsole_Update);
	HOOKFUNC(MushroomWallDoor_SetDoorway);
	HOOKFUNC(VoteBanSystem_AddVote);
	HOOKFUNC(PlatformSpecificData_Serialize);
	HOOKFUNC(Constants_1_GetBroadcastVersion);
	HOOKFUNC(Constants_1_IsVersionModded);
	HOOKFUNC(LogicGameFlowNormal_IsGameOverDueToDeath);
	HOOKFUNC(LogicGameFlowHnS_IsGameOverDueToDeath);
	HOOKFUNC(PlayerControl_CoSetRole);
	HOOKFUNC(NetworkedPlayerInfo_Serialize);
	HOOKFUNC(NetworkedPlayerInfo_Deserialize);
	HOOKFUNC(DisconnectPopup_DoShow);
	HOOKFUNC(EditAccountUsername_SaveUsername);
	HOOKFUNC(GameManager_DidImpostorsWin);
	HOOKFUNC(ShipStatus_HandleRpc);
	HOOKFUNC(ExileController_BeginForGameplay);
	HOOKFUNC(ChatBubble_SetText);
	HOOKFUNC(PlayerControl_CmdCheckVanish);
	HOOKFUNC(PlayerControl_CmdCheckAppear);
	HOOKFUNC(PlayerControl_SetRoleInvisibility);
	HOOKFUNC(ShipStatus_UpdateSystem);
	HOOKFUNC(PlayerControl_CmdCheckProtect);
	//HOOKFUNC(MeetingHud_RpcVotingComplete);
	HOOKFUNC(MeetingHud_CheckForEndVoting);
	HOOKFUNC(AccountManager_CanPlayOnline);
	HOOKFUNC(LogicOptions_GetAnonymousVotes);
	HOOKFUNC(LogicOptions_GetVisualTasks);
	HOOKFUNC(AssetReference_InstantiateAsync_1);
	HOOKFUNC(AprilFoolsMode_ShouldFlipSkeld);
	HOOKFUNC(MatchMakerGameButton_SetGame);
	HOOKFUNC(ModManager_LateUpdate);
	HOOKFUNC(EndGameNavigation_ShowDefaultNavigation);
	HOOKFUNC(PlayerControl_SetLevel);
	HOOKFUNC(Vent_TryMoveToVent);
	HOOKFUNC(PlayerControl_get_CalculatedAlpha);
	HOOKFUNC(PlayerControl_get_Visible);
	HOOKFUNC(MultiplayerSettingsData_get_ChatMode);
	//HOOKFUNC(VentilationSystem_Update);
	HOOKFUNC(PlayerPhysics_RpcExitVent);
	HOOKFUNC(PlayerControl_IsFlashlightEnabled);
	HOOKFUNC(PlayerControl_OnDestroy);
	HOOKFUNC(MapCountOverlay_OnEnable);
	HOOKFUNC(MapCountOverlay_OnDisable);
	HOOKFUNC(BanMenu_Select);
	HOOKFUNC(IntroCutscene_ShowTeam);
	HOOKFUNC(LogicOptionsHnS_GetCrewmateLeadTime);
	HOOKFUNC(GameContainer_SetupGameInfo);
	HOOKFUNC(ChatNotification_SetUp);
	HOOKFUNC(FindAGameManager_Update);
	HOOKFUNC(PlayerControl_RpcPlayAnimation);
	HOOKFUNC(PlayerControl_RpcSetScanner);
	HOOKFUNC(FreeChatInputField_UpdateCharCount);
	HOOKFUNC(ObjectPoolBehavior_InitPool);
	HOOKFUNC(PlayerControl_RpcSetRole);
	HOOKFUNC(ShipStatus_AddTasksFromList);
	HOOKFUNC(PlayerControl_Start);
	HOOKFUNC(MainMenuManager_LateUpdate);
	HOOKFUNC(SoundManager_PlaySound);
	HOOKFUNC(GameStartManager_ReallyBegin);
	HOOKFUNC(ViperDeadBody_FixedUpdate);
	HOOKFUNC(PlayerControl_RpcSetNamePlate);
	HOOKFUNC(RoleBehaviour_get_CommsSabotaged);
	HOOKFUNC(VitalsMinigame_Update);
	HOOKFUNC(EndGameManager_ShowButtons);
	HOOKFUNC(ShhhBehaviour_PlayAnimation);
	// HOOKFUNC(RoleBehaviour_get_NiceName);
	HOOKFUNC(RoleBehaviour_get_Blurb);
	HOOKFUNC(IntroCutscene_CoBegin);
	HOOKFUNC(RoleBehaviour_AppendTaskHint);
	HOOKFUNC(FriendsListButton_Update);
	HOOKFUNC(ProgressTracker_FixedUpdate);
	HOOKFUNC(HideAndSeekTimerBar_Update);
	HOOKFUNC(LobbyInfoPane_Update);
	HOOKFUNC(Mushroom_FixedUpdate);
	HOOKFUNC(ShadowCollab_OnEnable);
#ifndef __ANDROID__
	HOOKFUNC(PassiveButton_ReceiveClickDown);
	HOOKFUNC(PassiveButton_ReceiveRepeatDown);
	HOOKFUNC(PassiveButton_ReceiveClickUp);
	HOOKFUNC(PassiveButton_ReceiveMouseOver);
#endif
	HOOKFUNC(Screen_SetResolution);
	HOOKFUNC(ChatController_Toggle);
	HOOKFUNC(MapBehaviour_FixedUpdate);
	HOOKFUNC(RoomTracker_FixedUpdate);
	HOOKFUNC(EngineerRole_FixedUpdate);
	HOOKFUNC(ScientistRole_Update);
	HOOKFUNC(TrackerRole_FixedUpdate);
	HOOKFUNC(DetectiveRole_FixedUpdate);
	HOOKFUNC(GuardianAngelRole_FixedUpdate);
	HOOKFUNC(ShapeshifterRole_FixedUpdate);
	HOOKFUNC(MeetingHud_CastVote);
	HOOKFUNC(MatchInfoHudButton_Update);
	HOOKFUNC(KillButton_DoClick);
	HOOKFUNC(MatchInfoGuide_Update);
	HOOKFUNC(PlayerIdentifierButton_Populate);
	HOOKFUNC(GameManager_ReviveEveryoneFreeplay);
	HOOKFUNC(PlayerControl_Die);
	HOOKFUNC(PlayerVoteArea_SetCosmetics);
	HOOKFUNC(PlayerPhysics_BootFromVent);
	HOOKFUNC(PlayerControl_SetKillTimer);
	HOOKFUNC(VentilationSystem_UpdateSystem);
	HOOKFUNC(InnerNetClient_SetEndpoint);
	HOOKFUNC(NotificationPopper_AddDisconnectMessage);
	HOOKFUNC(PlayerControl_CheckColor);
	HOOKFUNC(PlayerPhysics_HandleRpc);
	HOOKFUNC(LobbyNotificationMessage_SetUp);
	HOOKFUNC(NetworkedPlayerInfo_UpdateNamePlate);
	HOOKFUNC(GameStartManager_ResetStartState);
	HOOKFUNC(CustomNetworkTransform_HandleRpc);
	HOOKFUNC(PlayerControl_CmdCheckUseZipline);
	HOOKFUNC(SpiritGuideRole_FixedUpdate);

#ifndef __ANDROID__
	if (!HookFunction(&(PVOID&)oPresent, dPresent, "D3D_PRESENT_FUNCTION")) return;
#endif

	DetourTransactionCommit();
}

void DetourUninitialization()
 {
	DetourTransactionBegin();
	DetourUpdateThread(GetCurrentThread());


	UNHOOKFUNC(PlayerPurchasesData_GetPurchase);
	UNHOOKFUNC(PlayerPhysics_FixedUpdate);
	UNHOOKFUNC(GameObject_SetActive);
	UNHOOKFUNC(SceneManager_Internal_ActiveSceneChanged);
	UNHOOKFUNC(PlayerControl_FixedUpdate);
	UNHOOKFUNC(PlayerControl_get_CanMove);
	UNHOOKFUNC(PlayerControl_RpcSyncSettings);
	UNHOOKFUNC(PlayerControl_Shapeshift);
	UNHOOKFUNC(PlayerControl_CmdCheckShapeshift);
	UNHOOKFUNC(PlayerControl_CmdCheckRevertShapeshift);
	UNHOOKFUNC(PlayerControl_ProtectPlayer);
	UNHOOKFUNC(MeetingHud_Update);
	UNHOOKFUNC(MeetingHud_PopulateResults);
	UNHOOKFUNC(AirshipStatus_CalculateLightRadius);
	UNHOOKFUNC(ShipStatus_CalculateLightRadius);
	UNHOOKFUNC(ShipStatus_OnEnable);
	UNHOOKFUNC(PolusShipStatus_OnEnable);
	UNHOOKFUNC(AirshipStatus_OnEnable);
	UNHOOKFUNC(FungleShipStatus_OnEnable);
	UNHOOKFUNC(SabotageSystemType_SetInitialSabotageCooldown);
	UNHOOKFUNC(Vent_CanUse);
	UNHOOKFUNC(Vent_EnterVent);
	UNHOOKFUNC(Vent_ExitVent);
	//UNHOOKFUNC(PlayerBanData_get_IsBanned);
	UNHOOKFUNC(PlayerBanData_get_BanMinutesLeft);
	//UNHOOKFUNC(PlayerBanData_get_BanPoints);
	UNHOOKFUNC(AutoOpenDoor_DoUpdate);
	UNHOOKFUNC(ChatBubble_SetName);
	UNHOOKFUNC(ChatController_AddChat);
	UNHOOKFUNC(ChatController_SetVisible);
	UNHOOKFUNC(GameStartManager_Update);
	UNHOOKFUNC(HudManager_Update);
	UNHOOKFUNC(ScreenJoystick_FixedUpdate);
	UNHOOKFUNC(KeyboardJoystick_Update);
	UNHOOKFUNC(Camera_ScreenToWorldPoint);
	UNHOOKFUNC(PlainDoor_SetDoorway);
	UNHOOKFUNC(PlayerControl_MurderPlayer);
	UNHOOKFUNC(PlayerControl_CmdCheckMurder);
	UNHOOKFUNC(PlayerControl_CheckMurder);
	UNHOOKFUNC(PlayerControl_CompleteTask);
	UNHOOKFUNC(PlayerControl_StartMeeting);
	UNHOOKFUNC(RoleManager_SelectRoles);
	//UNHOOKFUNC(RoleManager_AssignRolesForTeam);
	//UNHOOKFUNC(RoleManager_AssignRolesFromList);
	UNHOOKFUNC(PlayerControl_HandleRpc);
	UNHOOKFUNC(PlayerControl_RpcStartMeeting);
	UNHOOKFUNC(PlayerControl_CmdReportDeadBody);
	UNHOOKFUNC(PlayerControl_RpcSendChat);
	UNHOOKFUNC(Renderer_set_enabled);
	UNHOOKFUNC(MeetingHud_Awake);
	UNHOOKFUNC(MeetingHud_Close);
	UNHOOKFUNC(InnerNetClient_Update);
	UNHOOKFUNC(AmongUsClient_OnGameJoined);
	UNHOOKFUNC(PlayerControl_OnGameStart);
	UNHOOKFUNC(AmongUsClient_OnPlayerLeft);
	UNHOOKFUNC(AmongUsClient_OnPlayerJoined);
	UNHOOKFUNC(CustomNetworkTransform_SnapTo);
	UNHOOKFUNC(LobbyBehaviour_Start);
	UNHOOKFUNC(LobbyBehaviour_Update);
	//UNHOOKFUNC(NoShadowBehaviour_LateUpdate);
	UNHOOKFUNC(FollowerCamera_Update);
	UNHOOKFUNC(DoorBreakerGame_Start);
	UNHOOKFUNC(DoorCardSwipeGame_Begin);
	UNHOOKFUNC(Debug_Log);
	UNHOOKFUNC(Debug_LogError);
	UNHOOKFUNC(Debug_LogException);
	UNHOOKFUNC(Debug_LogWarning);
	UNHOOKFUNC(VersionShower_Start);
	UNHOOKFUNC(EOSManager_StartInitialLoginFlow);
	UNHOOKFUNC(EOSManager_BeginLoginFlowWithDeviceID);
	UNHOOKFUNC(EOSManager_LoginFromAccountTab);
	UNHOOKFUNC(EOSManager_InitializePlatformInterface);
	UNHOOKFUNC(EOSManager_IsFreechatAllowed);
	UNHOOKFUNC(EOSManager_IsAllowedOnline);
	UNHOOKFUNC(EOSManager_IsFriendsListAllowed);
	UNHOOKFUNC(ChatController_Update);
	UNHOOKFUNC(ChatController_SendFreeChat);
	UNHOOKFUNC(TextBoxTMP_IsCharAllowed);
	UNHOOKFUNC(TextBoxTMP_SetText);
	UNHOOKFUNC(ShipStatus_RpcUpdateSystem);
	UNHOOKFUNC(ShipStatus_RpcCloseDoorsOfType);
	UNHOOKFUNC(InnerNetClient_EnqueueDisconnect);
	UNHOOKFUNC(GameManager_RpcEndGame);
	UNHOOKFUNC(PlayerControl_TurnOnProtection);
	UNHOOKFUNC(PlayerControl_RemoveProtection);
	UNHOOKFUNC(AmongUsClient_OnGameEnd);
	UNHOOKFUNC(InnerNetClient_DisconnectInternal);
	UNHOOKFUNC(LogicOptions_GetKillDistance);
	//UNHOOKFUNC(LogicOptions_GetTaskBarMode);
	UNHOOKFUNC(AccountManager_UpdateKidAccountDisplay);
	UNHOOKFUNC(PlayerStorageManager_OnReadPlayerPrefsComplete);
	UNHOOKFUNC(EOSManager_UpdatePermissionKeys);
	UNHOOKFUNC(EOSManager_Update);
	UNHOOKFUNC(EOSManager_get_ProductUserId);
	UNHOOKFUNC(ExileController_ReEnableGameplay);
	//UNHOOKFUNC(ActivityManager_UpdateActivity);
	UNHOOKFUNC(PingTracker_Update);
	UNHOOKFUNC(FriendsListUI_UpdateFriendCodeUI);
	UNHOOKFUNC(KillOverlay_ShowKillAnimation_1);
	UNHOOKFUNC(KillButton_SetTarget);
	UNHOOKFUNC(ImpostorRole_FindClosestTarget);
	UNHOOKFUNC(MushroomDoorSabotageMinigame_Begin);
	//UNHOOKFUNC(AmongUsClient_CoStartGameHost);
	UNHOOKFUNC(Console_CanUse);
	UNHOOKFUNC(Ladder_SetDestinationCooldown);
	UNHOOKFUNC(ZiplineConsole_Update);
	UNHOOKFUNC(MushroomWallDoor_SetDoorway);
	UNHOOKFUNC(VoteBanSystem_AddVote);
	UNHOOKFUNC(PlatformSpecificData_Serialize);
	UNHOOKFUNC(Constants_1_GetBroadcastVersion);
	UNHOOKFUNC(Constants_1_IsVersionModded);
	UNHOOKFUNC(LogicGameFlowNormal_IsGameOverDueToDeath);
	UNHOOKFUNC(LogicGameFlowHnS_IsGameOverDueToDeath);
	UNHOOKFUNC(PlayerControl_CoSetRole);
	UNHOOKFUNC(NetworkedPlayerInfo_Serialize);
	UNHOOKFUNC(NetworkedPlayerInfo_Deserialize);
	UNHOOKFUNC(DisconnectPopup_DoShow);
	UNHOOKFUNC(EditAccountUsername_SaveUsername);
	UNHOOKFUNC(GameManager_DidImpostorsWin);
	UNHOOKFUNC(ShipStatus_HandleRpc);
	UNHOOKFUNC(ExileController_BeginForGameplay);
	UNHOOKFUNC(ChatBubble_SetText);
	UNHOOKFUNC(PlayerControl_CmdCheckVanish);
	UNHOOKFUNC(PlayerControl_CmdCheckAppear);
	UNHOOKFUNC(PlayerControl_SetRoleInvisibility);
	UNHOOKFUNC(ShipStatus_UpdateSystem);
	UNHOOKFUNC(PlayerControl_CmdCheckProtect);
	//UNHOOKFUNC(MeetingHud_RpcVotingComplete);
	UNHOOKFUNC(MeetingHud_CheckForEndVoting);
	UNHOOKFUNC(AccountManager_CanPlayOnline);
	UNHOOKFUNC(LogicOptions_GetAnonymousVotes);
	UNHOOKFUNC(LogicOptions_GetVisualTasks);
	UNHOOKFUNC(AssetReference_InstantiateAsync_1);
	UNHOOKFUNC(AprilFoolsMode_ShouldFlipSkeld);
	UNHOOKFUNC(MatchMakerGameButton_SetGame);
	UNHOOKFUNC(ModManager_LateUpdate);
	UNHOOKFUNC(EndGameNavigation_ShowDefaultNavigation);
	UNHOOKFUNC(PlayerControl_SetLevel);
	UNHOOKFUNC(Vent_TryMoveToVent);
	UNHOOKFUNC(PlayerControl_get_CalculatedAlpha);
	UNHOOKFUNC(PlayerControl_get_Visible);
	UNHOOKFUNC(MultiplayerSettingsData_get_ChatMode);
	//UNHOOKFUNC(VentilationSystem_Update);
	UNHOOKFUNC(PlayerPhysics_RpcExitVent);
	UNHOOKFUNC(PlayerControl_IsFlashlightEnabled);
	UNHOOKFUNC(PlayerControl_OnDestroy);
	UNHOOKFUNC(MapCountOverlay_OnEnable);
	UNHOOKFUNC(MapCountOverlay_OnDisable);
	UNHOOKFUNC(BanMenu_Select);
	UNHOOKFUNC(IntroCutscene_ShowTeam);
	UNHOOKFUNC(LogicOptionsHnS_GetCrewmateLeadTime);
	UNHOOKFUNC(GameContainer_SetupGameInfo);
	UNHOOKFUNC(ChatNotification_SetUp);
	UNHOOKFUNC(FindAGameManager_Update);
	UNHOOKFUNC(PlayerControl_RpcPlayAnimation);
	UNHOOKFUNC(PlayerControl_RpcSetScanner);
	UNHOOKFUNC(FreeChatInputField_UpdateCharCount);
	UNHOOKFUNC(ObjectPoolBehavior_InitPool);
	UNHOOKFUNC(PlayerControl_RpcSetRole);
	UNHOOKFUNC(ShipStatus_AddTasksFromList);
	UNHOOKFUNC(PlayerControl_Start);
	UNHOOKFUNC(MainMenuManager_LateUpdate);
	UNHOOKFUNC(SoundManager_PlaySound);
	UNHOOKFUNC(GameStartManager_ReallyBegin);
	UNHOOKFUNC(ViperDeadBody_FixedUpdate);
	UNHOOKFUNC(PlayerControl_RpcSetNamePlate);
	UNHOOKFUNC(RoleBehaviour_get_CommsSabotaged);
	UNHOOKFUNC(VitalsMinigame_Update);
	UNHOOKFUNC(EndGameManager_ShowButtons);
	UNHOOKFUNC(ShhhBehaviour_PlayAnimation);
	// UNHOOKFUNC(RoleBehaviour_get_NiceName);
	UNHOOKFUNC(RoleBehaviour_get_Blurb);
	UNHOOKFUNC(IntroCutscene_CoBegin);
	UNHOOKFUNC(RoleBehaviour_AppendTaskHint);
	UNHOOKFUNC(FriendsListButton_Update);
	UNHOOKFUNC(ProgressTracker_FixedUpdate);
	UNHOOKFUNC(HideAndSeekTimerBar_Update);
	UNHOOKFUNC(LobbyInfoPane_Update);
	UNHOOKFUNC(Mushroom_FixedUpdate);
	UNHOOKFUNC(ShadowCollab_OnEnable);
#ifndef __ANDROID__
	UNHOOKFUNC(PassiveButton_ReceiveClickDown);
	UNHOOKFUNC(PassiveButton_ReceiveRepeatDown);
	UNHOOKFUNC(PassiveButton_ReceiveClickUp);
	UNHOOKFUNC(PassiveButton_ReceiveMouseOver);
#endif
	UNHOOKFUNC(Screen_SetResolution);
	UNHOOKFUNC(ChatController_Toggle);
	UNHOOKFUNC(MapBehaviour_FixedUpdate);
	UNHOOKFUNC(RoomTracker_FixedUpdate);
	UNHOOKFUNC(EngineerRole_FixedUpdate);
	UNHOOKFUNC(GuardianAngelRole_FixedUpdate);
	UNHOOKFUNC(ShapeshifterRole_FixedUpdate);
	UNHOOKFUNC(MeetingHud_CastVote);
	UNHOOKFUNC(MatchInfoHudButton_Update);
	UNHOOKFUNC(KillButton_DoClick);
	UNHOOKFUNC(MatchInfoGuide_Update);
	UNHOOKFUNC(PlayerIdentifierButton_Populate);
	UNHOOKFUNC(GameManager_ReviveEveryoneFreeplay);
	UNHOOKFUNC(PlayerControl_Die);
	UNHOOKFUNC(PlayerVoteArea_SetCosmetics);
	UNHOOKFUNC(PlayerPhysics_BootFromVent);
	UNHOOKFUNC(PlayerControl_SetKillTimer);
	UNHOOKFUNC(VentilationSystem_UpdateSystem);
	UNHOOKFUNC(InnerNetClient_SetEndpoint);
	UNHOOKFUNC(NotificationPopper_AddDisconnectMessage);
	UNHOOKFUNC(PlayerControl_CheckColor);
	UNHOOKFUNC(PlayerPhysics_HandleRpc);
	UNHOOKFUNC(LobbyNotificationMessage_SetUp);
	UNHOOKFUNC(NetworkedPlayerInfo_UpdateNamePlate);
	UNHOOKFUNC(GameStartManager_ResetStartState);
	UNHOOKFUNC(CustomNetworkTransform_HandleRpc);
	UNHOOKFUNC(PlayerControl_CmdCheckUseZipline);
	UNHOOKFUNC(SpiritGuideRole_FixedUpdate);

#ifdef __ANDROID__
	if (DetourDetach(Android_GetEglSwapBuffersOriginalPtr(), Android_GetEglSwapBuffersDetour()) != 0) return;
#else
	if (DetourDetach(&(PVOID&)oPresent, dPresent) != 0) return;
#endif

	DetourTransactionCommit();
	DirectX::Shutdown();
}
