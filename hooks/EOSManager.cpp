#include "pch-il2cpp.h"
#include "_hooks.h"
#include "logger.h"
#include "state.hpp"
#include <regex>
#ifdef __ANDROID__
#include "android/backend/android_input.h"
#include <chrono>
#endif

static bool isGuestAccount = false;

void fakeSuccessfulLogin(EOSManager* eosManager)
{
	/*eosManager->fields.loginFlowFinished = true;
	EOSManager_HasFinishedLoginFlow(eosManager, NULL);*/
	auto player = app::DataManager_get_Player(nullptr);
	static FieldInfo* field = il2cpp_class_get_field_from_name(player->klass, "account");
	LOG_ASSERT(field != nullptr);
	auto account = (PlayerAccountData*)il2cpp_field_get_value_object(field, player);
	//PlayerAccountData_set_LoginStatus(account, EOSManager_AccountLoginStatus__Enum::LoggedIn, NULL);
	static FieldInfo* field1 = il2cpp_class_get_field_from_name(account->klass, "loginStatus");
	auto loggedIn = EOSManager_AccountLoginStatus__Enum::LoggedIn;
	il2cpp_field_set_value((Il2CppObject*)account, field1, &loggedIn);
}

void setUsernameEAU(EditAccountUsername* eau) {
	bool isFriendCodeValid = !State.NewFriendCode.empty() && State.NewFriendCode.find(" ") == std::string::npos && State.NewFriendCode.length() <= 10;
	auto tmpText = (TMP_Text*)eau->fields.UsernameText;

	if (State.UseNewFriendCode && isFriendCodeValid) {
		std::string newFriendCode = "";
		for (auto i : State.NewFriendCode) {
			if (newFriendCode.ends_with(" ")) {
				break;
			}
			newFriendCode += tolower(i);
		}
		TMP_Text_set_text(tmpText, convert_to_string(newFriendCode), NULL);
	}
	else {
		auto textStr = convert_from_string(TMP_Text_get_text(tmpText, NULL));
		if (!textStr.empty()) {
			std::string newFriendCode = "";
			for (auto i : textStr) {
				newFriendCode += tolower(i);
			}
			TMP_Text_set_text(tmpText, convert_to_string(newFriendCode), NULL);
		}
		else {
			std::string newFriendCode = "";
			std::string randomString = GenerateRandomString();
			for (auto i : randomString) {
				newFriendCode += tolower(i);
			}
			TMP_Text_set_text(tmpText, convert_to_string(newFriendCode), NULL);
		}
	}
}

static void setIsKwsMinorSafe(EOSManager* eosManager, bool value) {
	if (!eosManager || !eosManager->klass) return;
	static FieldInfo* s_isKwsMinorField = nullptr;
	static bool s_lookedUp = false;
	if (!s_lookedUp) {
		s_isKwsMinorField = il2cpp_class_get_field_from_name((Il2CppClass*)eosManager->klass, "isKWSMinor");
		s_lookedUp = true;
	}
	if (s_isKwsMinorField) {
		il2cpp_field_set_value((Il2CppObject*)eosManager, s_isKwsMinorField, &value);
	}
}

void dEOSManager_StartInitialLoginFlow(EOSManager* __this, MethodInfo* method) {
	if (State.ShowHookLogs) Log.HookDebug("Hook dEOSManager_StartInitialLoginFlow executed", false);
#ifdef __ANDROID__
	if (!State.InnerslothAccountVerified) {
		LOG_INFO("Skipping Google Play initial login flow until Innersloth link is validated");
		State.ShowMenu = true;
		State.PanicMode = false;
		EOSManager_CloseStartupWaitScreen(__this, NULL);
		return;
	}
	LOG_INFO("Auto-signing in with EOS DeviceID flow (skipping Google Play Games)");
	State.PendingInnerslothLogin = false;
	if (!State.PanicMode) {
		setIsKwsMinorSafe(__this, false);
	}
	EOSManager_StartTempAccountFlow(__this, NULL);
	fakeSuccessfulLogin(__this);
	EOSManager_CloseStartupWaitScreen(__this, NULL);
	return;
#endif
	EOSManager_DeleteDeviceID(__this, NULL, NULL);
	if (!State.SpoofGuestAccount) {
		EOSManager_StartInitialLoginFlow(__this, method);
		EOSManager_EndMergeGuestAccountFlow(__this, method);
		return;
	}
	EOSManager_StartTempAccountFlow(__this, method);
	//isGuestAccount = true;
	EOSManager_CloseStartupWaitScreen(__this, method);
}

void dEOSManager_BeginLoginFlowWithDeviceID(EOSManager* __this, MethodInfo* method) {
	if (State.ShowHookLogs) Log.HookDebug("Hook dEOSManager_BeginLoginFlowWithDeviceID executed", false);
#ifndef __ANDROID__
	EOSManager_DeleteDeviceID(__this, NULL, NULL);
#endif
	if (!State.SpoofGuestAccount) {
		EOSManager_BeginLoginFlowWithDeviceID(__this, method);
		EOSManager_EndMergeGuestAccountFlow(__this, method);
		return;
	}
	EOSManager_StartTempAccountFlow(__this, method);
	isGuestAccount = true;
	EOSManager_CloseStartupWaitScreen(__this, method);
}

void dEOSManager_LoginFromAccountTab(EOSManager* __this, MethodInfo* method)
{
	if (State.ShowHookLogs) Log.HookDebug("Hook dEOSManager_LoginFromAccountTab executed", false);
#ifdef __ANDROID__
	if (!State.InnerslothAccountVerified) {
		State.ShowMenu = true;
		State.PanicMode = false;
		AndroidInput::OpenUrl("https://accounts.innersloth.com/");
		return;
	}
	// Re-signed APKs cannot use Google Play Games; use EOS DeviceID login flow instead
	LOG_INFO("Starting EOS DeviceID login flow from Account tab (Android)");
	EOSManager_StartTempAccountFlow(__this, NULL);
	fakeSuccessfulLogin(__this);
	EOSManager_CloseStartupWaitScreen(__this, NULL);
	return;
#endif
	EOSManager_LoginFromAccountTab(__this, method);
	if (State.SpoofGuestAccount) {
		LOG_DEBUG("Faking login");
		fakeSuccessfulLogin(__this);
	}
}

void dEOSManager_InitializePlatformInterface(EOSManager* __this, MethodInfo* method)
{
	if (State.ShowHookLogs) Log.HookDebug("Hook dEOSManager_InitializePlatformInterface executed", false);
	EOSManager_InitializePlatformInterface(__this, method);
	//LOG_DEBUG("Skipping device identification");
	//__this->fields.platformInitialized = true;
}

bool dEOSManager_IsFreechatAllowed(EOSManager* __this, MethodInfo* method)
{
	bool ret = !isGuestAccount || IsInGame() || IsInLobby();
#ifdef __ANDROID__
	if (State.InnerslothAccountVerified) ret = true;
#endif
	if (State.ShowHookLogs) Log.HookDebug("Hook dEOSManager_IsFreechatAllowed executed", false);
	return ret;
}

void dEOSManager_IsAllowedOnline(EOSManager* __this, bool canOnline, MethodInfo* method)
{
	if (State.ShowHookLogs) Log.HookDebug("Hook dEOSManager_IsAllowedOnline executed", false);
#ifdef __ANDROID__
	if (State.InnerslothAccountVerified) {
		LOG_INFO("dEOSManager_IsAllowedOnline forcing canOnline=true");
		fakeSuccessfulLogin(__this);
		EOSManager_IsAllowedOnline(__this, true, method);
		return;
	}
#endif
	if (State.SpoofGuestAccount) {
		EOSManager_IsAllowedOnline(__this, true, method);
		return;
	}
	EOSManager_IsAllowedOnline(__this, canOnline, method);
}

QuickChatModes__Enum dMultiplayerSettingsData_get_ChatMode(MultiplayerSettingsData* __this, QuickChatModes__Enum value, MethodInfo* method) {
	bool commandsAllowed = (State.ReadAndSendSickoChat || State.ExtraCommands) && (IsInGame() || IsInLobby());
	State.CurrentChatMode = MultiplayerSettingsData_get_ChatMode(__this, value, method);
#ifdef __ANDROID__
	if (State.InnerslothAccountVerified && !State.PanicMode) {
		State.CurrentChatMode = QuickChatModes__Enum::FreeChatOrQuickChat;
		return QuickChatModes__Enum::FreeChatOrQuickChat;
	}
#endif
	return commandsAllowed ? QuickChatModes__Enum::FreeChatOrQuickChat : State.CurrentChatMode;
}

bool dEOSManager_IsFriendsListAllowed(EOSManager* __this, MethodInfo* method)
{
	if (State.ShowHookLogs) Log.HookDebug("Hook dEOSManager_IsFriendsListAllowed executed", false);
	return app::EOSManager_IsFriendsListAllowed(__this, method);
}

void dEOSManager_UpdatePermissionKeys(EOSManager* __this, void* callback, MethodInfo* method) {
	if (State.ShowHookLogs) Log.HookDebug("Hook dEOSManager_UpdatePermissionKeys executed", false);
	/*Il2CppClass* klass = get_class("Assembly-CSharp, EOSManager");
	LOG_ASSERT(klass);
	FieldInfo* field = il2cpp_class_get_field_from_name(klass, "isKWSMinor");
	LOG_ASSERT(field);
	bool value = false;
	il2cpp_field_set_value((Il2CppObject*)__this, field, &value);*/

	app::EOSManager_UpdatePermissionKeys(__this, callback, method);
}

void dEOSManager_Update(EOSManager* __this, MethodInfo* method) {
	if (State.ShowHookLogs) Log.HookDebug("Hook dEOSManager_Update executed", false);
	static bool hasDeletedDeviceId = false;
	//__this->fields.ageOfConsent = 0; //why tf does amogus have an age of consent lmao
	//if (State.SpoofFriendCode) __this->fields.friendCode = convert_to_string(State.FakeFriendCode);
	EOSManager_Update(__this, method);
	//EOSManager_set_FriendCode(__this, __this->fields.friendCode, NULL);
#ifdef __ANDROID__
	if (State.InnerslothAccountVerified) {
		if (!State.PanicMode) {
			setIsKwsMinorSafe(__this, false);
		}
		if (State.UseMicroGLogin) {
			static auto s_lastMicroGCheck = std::chrono::steady_clock::now();
			auto now = std::chrono::steady_clock::now();
			// Proactively refresh the 1-hour Google ID token every 45 minutes in the background so EOS never logs out
			if (std::chrono::duration_cast<std::chrono::minutes>(now - s_lastMicroGCheck).count() >= 45) {
				s_lastMicroGCheck = now;
				if (!AndroidInput::IsMicroGRefreshInProgress()) {
					LOG_INFO("Proactive 45-minute background microG Google ID token refresh");
					AndroidInput::RefreshMicroGTokenAsync(true, false, false);
				}
			}
		}
		if (State.PendingInnerslothLogin) {
			State.PendingInnerslothLogin = false;
			LOG_INFO("Triggering EOS login flow after account verification");
			EOSManager_StartTempAccountFlow(__this, NULL);
			EOSManager_CloseStartupWaitScreen(__this, NULL);
		}
		fakeSuccessfulLogin(__this);
	}
#endif
	if (State.SpoofGuestAccount) {
		fakeSuccessfulLogin(__this);
	}

	if (State.SpoofLevel) {
		auto player = DataManager_get_Player(NULL);
		auto stats = PlayerData_get_Stats(player, NULL);
		int fakeLevel = State.SafeMode ? std::clamp(State.FakeLevel, 1, 100001) : State.FakeLevel;
		stats->fields.level = fakeLevel - 1;
		AbstractSaveData_Save((AbstractSaveData*)player, NULL);
	}
}

String* dEOSManager_get_ProductUserId(EOSManager* __this, MethodInfo* method) {
	if (State.ShowHookLogs) Log.HookDebug("Hook dEOSManager_get_ProductUserId executed", false);
	auto puid = EOSManager_get_ProductUserId(__this, method);
	if (State.UseGuestPuid && State.GuestPuid != "")
		return convert_to_string(State.FakePuid);
	return puid;
}

void dPlatformSpecificData_Serialize(PlatformSpecificData* __this, MessageWriter* writer, MethodInfo* method) {
	if (State.ShowHookLogs) Log.HookDebug("Hook dPlatformSpecificData_Serialize executed", false);
	if (!State.PanicMode) {
		if (State.SpoofPlatform) __this->fields.Platform = Platforms__Enum(State.FakePlatform + 1);
		if (State.FakePlatform == (int)Platforms__Enum::Xbox)
			__this->fields.XboxPlatformId = State.FakeXboxId;
		if (State.FakePlatform == (int)Platforms__Enum::Playstation)
			__this->fields.PsnPlatformId = State.FakePsnId;
		if (State.SpoofPlName) __this->fields.PlatformName = convert_to_string(State.FakePlName);
	}
	PlatformSpecificData_Serialize(__this, writer, method);
}

void dEditAccountUsername_SaveUsername(EditAccountUsername* __this, MethodInfo* method) {
	if (State.ShowHookLogs) Log.HookDebug("Hook dEditAccountUsername_SaveUsername executed", false);
	setUsernameEAU(__this);
	EditAccountUsername_SaveUsername(__this, method);
}