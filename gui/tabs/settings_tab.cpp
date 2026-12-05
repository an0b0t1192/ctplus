#include "pch-il2cpp.h"
#include "settings_tab.h"
#include "utility.h"
#include "gui-helpers.hpp"
#include "state.hpp"
#include "game.h"
#include "achievements.hpp"
#include "DirectX.h"
#include "imgui/imgui_impl_win32.h" // ImGui_ImplWin32_GetDpiScaleForHwnd
#include "theme.hpp" // ApplyTheme
#ifdef __ANDROID__
#include "android/backend/android_input.h"
#endif
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>

namespace SettingsTab {
	static constexpr const char* INNERSLOTH_LOGIN_URL = "https://accounts.innersloth.com/";

	static std::string TrimString(const std::string& input) {
		size_t start = 0;
		while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) {
			++start;
		}
		size_t end = input.size();
		while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
			--end;
		}
		return input.substr(start, end - start);
	}

	static bool ValidateInnerslothLink(const std::string& rawLink, std::string& normalizedOut, std::string& errorOut) {
		std::string trimmed = TrimString(rawLink);
		if (trimmed.empty()) {
			errorOut = "Please paste the link copied after signing in on Innersloth.";
			return false;
		}

		std::string lower = trimmed;
		std::transform(lower.begin(), lower.end(), lower.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });

		// Accept official Among Us / Innersloth / EOS deep-link callbacks
		if (lower.rfind("amongus://", 0) == 0 ||
			lower.rfind("com.innersloth.spacemafia://", 0) == 0 ||
			(lower.rfind("eos.", 0) == 0 && lower.find("://") != std::string::npos)) {
			size_t schemeEnd = lower.find("://") + 3;
			if (trimmed.size() <= schemeEnd + 2) {
				errorOut = "The Innersloth callback link is incomplete.";
				return false;
			}
			normalizedOut = trimmed;
			errorOut.clear();
			return true;
		}

		if (lower.rfind("https://", 0) != 0) {
			errorOut = "The link must start with https:// (official Innersloth website).";
			return false;
		}

		size_t hostStart = 8; // strlen("https://")
		size_t hostEnd = lower.find_first_of("/?#: ", hostStart);
		std::string host = (hostEnd == std::string::npos)
			? lower.substr(hostStart)
			: lower.substr(hostStart, hostEnd - hostStart);

		bool isOfficialHost = (host == "accounts.innersloth.com" ||
			host == "innersloth.com" ||
			(host.size() > 15 && host.compare(host.size() - 15, 15, ".innersloth.com") == 0));

		if (!isOfficialHost) {
			errorOut = "Invalid domain. Please use a link from the official Innersloth site (accounts.innersloth.com).";
			return false;
		}

		std::string rest = (hostEnd == std::string::npos) ? "" : lower.substr(hostEnd);
		bool hasQueryOrFragment = (rest.find('?') != std::string::npos || rest.find('#') != std::string::npos);
		std::string pathOnly = rest;
		size_t qPos = pathOnly.find_first_of("?#");
		if (qPos != std::string::npos) pathOnly = pathOnly.substr(0, qPos);
		while (pathOnly.size() > 1 && pathOnly.back() == '/') pathOnly.pop_back();

		if (!hasQueryOrFragment && (pathOnly.empty() || pathOnly == "/" || pathOnly == "/login" || pathOnly == "/client/login")) {
			errorOut = "Please sign in on the Innersloth website first, then copy the resulting account link.";
			return false;
		}

		normalizedOut = trimmed;
		errorOut.clear();
		return true;
	}

	enum Groups {
		General,
		Spoofing,
		Customization,
		Keybinds,
		Account
	};

	static bool openGeneral = true; //default to general tab group
	static bool openSpoofing = false;
	static bool openCustomization = false;
	static bool openKeybinds = false;
	static bool openAccount = false;

	void CloseOtherGroups(Groups group) {
		openGeneral = group == Groups::General;
		openSpoofing = group == Groups::Spoofing;
		openCustomization = group == Groups::Customization;
		openKeybinds = group == Groups::Keybinds;
		openAccount = group == Groups::Account;
	}

	void OpenSubGroup(const std::string& name) {
		if (name == "General") CloseOtherGroups(Groups::General);
		else if (name == "Spoofing") CloseOtherGroups(Groups::Spoofing);
		else if (name == "Customization") CloseOtherGroups(Groups::Customization);
		else if (name == "Keybinds") CloseOtherGroups(Groups::Keybinds);
		else if (name == "Account") CloseOtherGroups(Groups::Account);
	}
	void CheckKeybindEdit(bool hotKey) {
		State.KeybindsBeingEdited = State.KeybindsBeingEdited || hotKey;
	}

	void Render() {
		const bool loginRequired = !State.InnerslothAccountVerified;
		if (loginRequired) {
			CloseOtherGroups(Groups::Account);
		}

		ImGui::SameLine(100 * State.dpiScale);
		ImGui::BeginChild("###SettingsButtons", ImVec2(500 * State.dpiScale, 0), true, ImGuiWindowFlags_NoBackground);
		if (!loginRequired) {
			if (TabGroup("General", openGeneral)) {
				CloseOtherGroups(Groups::General);
			}
			ImGui::SameLine();
			if (TabGroup("Spoofing", openSpoofing)) {
				CloseOtherGroups(Groups::Spoofing);
			}
			ImGui::SameLine();
			if (TabGroup("Customization", openCustomization)) {
				CloseOtherGroups(Groups::Customization);
			}
			ImGui::SameLine();
#ifdef __ANDROID__
			if (TabGroup("HUD Buttons", openKeybinds)) {
#else
			if (TabGroup("Keybinds", openKeybinds)) {
#endif
				CloseOtherGroups(Groups::Keybinds);
			}
			ImGui::SameLine();
		}
		if (TabGroup("Account", openAccount)) {
			CloseOtherGroups(Groups::Account);
		}

		ImGui::BeginChild("###Settings", ImVec2(500 * State.dpiScale, 0), true, ImGuiWindowFlags_NoBackground);
		if (openAccount) {
			static std::string tokenInput = !State.ItchioToken.empty() ? State.ItchioToken : State.InnerslothAccountLink;
			static std::string statusError = "";
			static std::string statusSuccess = "";
			static bool syncedFromState = false;
			if (!syncedFromState) {
				tokenInput = !State.ItchioToken.empty() ? State.ItchioToken : State.InnerslothAccountLink;
				syncedFromState = true;
			}

			auto extractParam = [](const std::string& url, const std::string& key) -> std::string {
				std::string needle = key + "=";
				size_t pos = url.find(needle);
				while (pos != std::string::npos) {
					if (pos == 0 || url[pos - 1] == '?' || url[pos - 1] == '&' || url[pos - 1] == '#') {
						size_t start = pos + needle.size();
						size_t end = url.find_first_of("&#", start);
						std::string raw = (end == std::string::npos) ? url.substr(start) : url.substr(start, end - start);
						// Basic %XX URL decode
						std::string out;
						out.reserve(raw.size());
						for (size_t i = 0; i < raw.size(); ++i) {
							if (raw[i] == '%' && i + 2 < raw.size()) {
								auto hexVal = [](char ch) -> int {
									if (ch >= '0' && ch <= '9') return ch - '0';
									if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
									if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
									return -1;
								};
								int hi = hexVal(raw[i + 1]);
								int lo = hexVal(raw[i + 2]);
								if (hi >= 0 && lo >= 0) {
									out.push_back(static_cast<char>((hi << 4) | lo));
									i += 2;
									continue;
								}
							}
							out.push_back(raw[i]);
						}
						return out;
					}
					pos = url.find(needle, pos + 1);
				}
				return "";
			};

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
			BoldText("microG Permanent Google Login");
			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			if (State.InnerslothAccountVerified && State.UseMicroGLogin) {
				ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.4f, 1.0f),
					"Status: Signed in permanently via microG (auto-refresh enabled).");
				if (!State.MicroGAccountEmail.empty()) {
					ImGui::Text("Google Account: %s", State.MicroGAccountEmail.c_str());
				}
			} else if (State.InnerslothAccountVerified) {
				ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.4f, 1.0f),
					"Status: Signed in (manual token/link).");
				const std::string& activeVal = !State.ItchioToken.empty() ? State.ItchioToken : State.InnerslothAccountLink;
				std::string masked(std::min<size_t>(activeVal.size(), 24), '*');
				ImGui::Text("Active credentials: %s", masked.c_str());
			} else {
				ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.2f, 1.0f),
					"REQUIRED STEP: Sign in with microG (ReVanced GmsCore) to stay logged in forever.");
			}

#ifdef __ANDROID__
			static std::string cachedMicroGPkg = "";
			static double lastMicroGProbeTime = -10.0;
			double nowSec = ImGui::GetTime();
			if (nowSec - lastMicroGProbeTime >= 3.0) {
				cachedMicroGPkg = AndroidInput::GetMicroGPackage();
				lastMicroGProbeTime = nowSec;
			}
			const bool microGInstalled = !cachedMicroGPkg.empty();
			const bool microGBusy = AndroidInput::IsMicroGRefreshInProgress();

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
			if (microGInstalled) {
				ImGui::TextColored(ImVec4(0.4f, 0.9f, 1.0f, 1.0f),
					"microG detected: %s", cachedMicroGPkg.c_str());
			} else {
				ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.2f, 1.0f),
					"microG (ReVanced GmsCore) not detected on this device.");
			}

			ImGui::TextWrapped(
				"1. Install ReVanced GmsCore (microG) and sign into your Google account once.\n"
				"2. Tap 'Sign In with microG (Permanent)' below.\n"
				"3. SickoMenu will automatically refresh your Google token forever (no 1-hour resets).");

			ImGui::Dummy(ImVec2(6, 6) * State.dpiScale);
			if (microGBusy) {
				ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.2f, 1.0f), "Connecting to microG...");
			} else {
				if (ColoredButton(ImVec4(0.15f, 0.75f, 0.3f, 1.0f), "Sign In with microG (Permanent)")) {
					statusError.clear();
					statusSuccess.clear();
					AndroidInput::RefreshMicroGTokenAsync(false, true, true);
				}
				ImGui::SameLine();
				if (ColoredButton(ImVec4(0.26f, 0.52f, 0.96f, 1.0f),
					microGInstalled ? "Open microG Settings" : "Install ReVanced GmsCore")) {
					AndroidInput::OpenMicroGApp();
					statusError.clear();
					statusSuccess = microGInstalled
						? "Opened microG. Sign into your Google account there, then return and tap 'Sign In with microG'."
						: "Opened ReVanced GmsCore download page. Install it, sign in once, then return here.";
				}
			}

			std::string mgStatus = AndroidInput::GetLastMicroGStatus();
			std::string mgError = AndroidInput::GetLastMicroGError();
			if (!mgError.empty()) {
				ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
				ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
				ImGui::TextWrapped("microG: %s", mgError.c_str());
				ImGui::PopStyleColor();
			} else if (!mgStatus.empty()) {
				ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
				ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.2f, 1.0f, 0.4f, 1.0f));
				ImGui::TextWrapped("%s", mgStatus.c_str());
				ImGui::PopStyleColor();
			}
#endif

			if (State.InnerslothAccountVerified) {
				ImGui::Dummy(ImVec2(6, 6) * State.dpiScale);
#ifdef __ANDROID__
				if (State.UseMicroGLogin && AnimatedButton("Refresh microG Token")) {
					AndroidInput::RefreshMicroGTokenAsync(true, true, false);
				}
				if (State.UseMicroGLogin) ImGui::SameLine();
#endif
				if (AnimatedButton("Retry Game Sign-In")) {
					State.PendingInnerslothLogin = true;
					statusSuccess = "Retrying Among Us EOS sign-in...";
				}
				ImGui::SameLine();
				if (ColoredButton(ImVec4(0.85f, 0.2f, 0.2f, 1.0f), "Sign Out & Restart")) {
					State.ItchioToken.clear();
					State.InnerslothAccountLink.clear();
					State.UseMicroGLogin = false;
					State.MicroGAccountEmail.clear();
					State.InnerslothAccountVerified = false;
					State.PendingInnerslothLogin = false;
					tokenInput.clear();
					statusError.clear();
					statusSuccess.clear();
					State.Save();
#ifdef __ANDROID__
					AndroidInput::RestartApp();
#endif
				}
			}

			ImGui::Dummy(ImVec2(8, 8) * State.dpiScale);
			if (ImGui::CollapsingHeader("Manual Login Fallback (Itch.io / Browser Token)")) {
				ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
				ImGui::TextWrapped(
					"Optional fallback if you prefer an Itch.io token or manual browser login instead of microG.");

				ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
				if (ColoredButton(ImVec4(0.26f, 0.52f, 0.96f, 1.0f), "Open Innersloth Browser Login")) {
#ifdef __ANDROID__
					AndroidInput::OpenUrl("https://accounts.innersloth.com/");
#else
					OpenLink("https://accounts.innersloth.com/");
#endif
					statusError.clear();
					statusSuccess = "Opened accounts.innersloth.com. Copy the link/token and paste it below.";
				}

				ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
				ImGui::Text("Link / Token:");
				ImGui::SetNextItemWidth(380 * State.dpiScale);
				InputStringWithHint("##GoogleOAuthInput", "Paste link or token...", &tokenInput, ImGuiInputTextFlags_Password);

				ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
#ifdef __ANDROID__
				if (AnimatedButton("Paste##GoogleOAuth")) {
					std::string clip = AndroidInput::GetClipboardText();
					if (!clip.empty()) {
						tokenInput = TrimString(clip);
						statusError.clear();
					} else {
						statusError = "Clipboard is empty. Copy the link or token from your browser first.";
					}
				}
				ImGui::SameLine();
#endif
				if (AnimatedButton("Clear##GoogleOAuth")) {
					tokenInput.clear();
					statusError.clear();
					statusSuccess.clear();
				}
				ImGui::SameLine();
				if (ColoredButton(ImVec4(0.15f, 0.75f, 0.3f, 1.0f), "Sign In & Restart Game")) {
					std::string trimmed = TrimString(tokenInput);
					bool hasSpace = false;
					for (char c : trimmed) {
						if (std::isspace(static_cast<unsigned char>(c))) {
							hasSpace = true;
							break;
						}
					}

					bool isInnerslothUrl =
						trimmed.rfind("https://accounts.innersloth.com", 0) == 0 ||
						trimmed.rfind("http://accounts.innersloth.com", 0) == 0 ||
						trimmed.rfind("https://account.innersloth.com", 0) == 0 ||
						trimmed.rfind("http://account.innersloth.com", 0) == 0;
					bool isAnyUrl =
						trimmed.rfind("https://", 0) == 0 ||
						trimmed.rfind("http://", 0) == 0;

					std::string extractedToken;
					if (isAnyUrl) {
						extractedToken = extractParam(trimmed, "id_token");
						if (extractedToken.empty()) extractedToken = extractParam(trimmed, "token");
						if (extractedToken.empty()) extractedToken = extractParam(trimmed, "access_token");
						if (extractedToken.empty()) extractedToken = extractParam(trimmed, "code");
					}

					if (hasSpace || (trimmed.size() < 16 && !isInnerslothUrl)) {
						statusSuccess.clear();
						statusError = "Invalid link or token. Copy the full link/token (no spaces).";
					} else if (isAnyUrl && !isInnerslothUrl && extractedToken.empty()) {
						statusSuccess.clear();
						statusError = "URL does not match accounts.innersloth.com and contains no OAuth token.";
					} else {
						if (isAnyUrl) {
							State.InnerslothAccountLink = trimmed;
							State.ItchioToken = extractedToken;
						} else {
							State.InnerslothAccountLink.clear();
							State.ItchioToken = trimmed;
						}
						State.UseMicroGLogin = false;
						State.InnerslothAccountVerified = true;
						State.PendingInnerslothLogin = true;
						tokenInput = trimmed;
						State.Save();
						statusError.clear();
						statusSuccess = "Credentials saved! Restarting game to sign in...";
#ifdef __ANDROID__
						AndroidInput::RestartApp();
#endif
					}
				}
			}

			if (!statusError.empty()) {
				ImGui::Dummy(ImVec2(6, 6) * State.dpiScale);
				ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
				ImGui::TextWrapped("Error: %s", statusError.c_str());
				ImGui::PopStyleColor();
			}
			if (!statusSuccess.empty()) {
				ImGui::Dummy(ImVec2(6, 6) * State.dpiScale);
				ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.2f, 1.0f, 0.4f, 1.0f));
				ImGui::TextWrapped("%s", statusSuccess.c_str());
				ImGui::PopStyleColor();
			}
		}
		if (openGeneral) {
			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
			if (ToggleButton("Allow Activating Keybinds while Chatting", &State.KeybindsWhileChatting)) {
				State.Save();
			}

			if (ToggleButton("Allow Clicking Through Menu UIs", &State.ClickThroughMenuUI)) {
				State.Save();
			}

			if (ToggleButton("Always Show Menu on Startup", &State.ShowMenuOnStartup)) {
				State.Save();
			}
			ImGui::SameLine();
			if (ToggleButton("Panic Warning", &State.PanicWarning)) {
				State.Save();
			}
			ImGui::SameLine();
			if (ToggleButton("Extra Commands", &State.ExtraCommands)) {
				State.Save();
			}

			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("Type \"/help\" in chat to see all available commands.");
			}
			ImGui::Dummy(ImVec2(7, 7) * State.dpiScale);
			ImGui::Separator();
			ImGui::Dummy(ImVec2(7, 7) * State.dpiScale);

			// sorry to anyone trying to read this code it is pretty messy
#pragma region New config menu, needs fixing
			/*
			std::vector<std::string> CONFIGS = GetAllConfigs();
			CONFIGS.push_back("[New]");
			CONFIGS.push_back("[Delete]");

			std::vector<const char*> CONFIGS_CHAR;

			for (const std::string& str : CONFIGS) {
				char* ch = new char[str.size() + 1];
				std::copy(str.begin(), str.end(), ch);
				ch[str.size()] = '\0';
				CONFIGS_CHAR.push_back(ch);
			}

			bool isNewConfig = CONFIGS.size() == 1;
			bool isDelete = false;

			int& selectedConfigInt = State.selectedConfigInt;
			std::string selectedConfig = CONFIGS[selectedConfigInt];

			if (CustomListBoxInt("Configs", &selectedConfigInt, CONFIGS_CHAR), 100 * State.dpiScale, ImVec4(0,0,0,0), ImGuiComboFlags_NoArrowButton) {
				isNewConfig = selectedConfigInt == CONFIGS.size() - 2;
				isDelete = selectedConfigInt == CONFIGS.size() - 1;
				if (!isNewConfig && !isDelete) State.selectedConfig = CONFIGS[selectedConfigInt];
				State.Save();
				State.Load();
			}

			if (isNewConfig || isDelete) {
				InputString("Name", &State.selectedConfig);
				if (isNewConfig && (AnimatedButton(CheckConfigExists(State.selectedConfig) ? "Overwrite" : "Save"))) {
					State.Save();
					CONFIGS = GetAllConfigs();

					selectedConfigInt = std::distance(CONFIGS.begin(), std::find(CONFIGS.begin(), CONFIGS.end(), State.selectedConfig));
				}

				if (isDelete && CheckConfigExists(State.selectedConfig)) {
					if (AnimatedButton("Delete")) {
						selectedConfigInt--;
						State.Delete();
						CONFIGS = GetAllConfigs();
						if (selectedConfigInt < 0) selectedConfigInt = 0;
					}
				}
			}*/
#pragma endregion

			InputString("Config Name", &State.selectedConfig);

			if (CheckConfigExists(State.selectedConfig) && AnimatedButton("Load Config"))
			{
				State.SaveConfig();
				State.Load();
				State.Save(); //actually save the selected config
			}
			if (CheckConfigExists(State.selectedConfig)) ImGui::SameLine();
			if (AnimatedButton("Save Config"))
			{
				State.SaveConfig();
				State.Save();
			}
			if (!CheckConfigExists(State.selectedConfig)) {
				ImGui::Text("Config name not found!");
			}

			static std::string configIoStatus = "";
			static bool configIoError = false;
			if (AnimatedButton("Export Config")) {
				try {
					if (State.selectedConfig.empty()) State.selectedConfig = "default";
					State.SaveConfig();
					State.Save();
					auto cfgPath = getModulePath(NULL).parent_path() / "SickoMenu" / "sicko-config" / std::format("{}.json", State.selectedConfig);
					std::ifstream inFile(cfgPath);
					nlohmann::ordered_json j = nlohmann::ordered_json::parse(inFile, nullptr, false);
					if (j.is_discarded() || !j.is_object()) {
						configIoError = true;
						configIoStatus = "Failed to read current config file.";
					} else {
						// Never export personal login tokens
						j.erase("ItchioToken");
						j.erase("InnerslothAccountLink");
						j.erase("InnerslothAccountVerified");
						j.erase("UseMicroGLogin");
						j.erase("MicroGAccountEmail");
						State.PendingClipboardText = j.dump();
						configIoError = false;
						configIoStatus = "Exported '" + State.selectedConfig + "' to clipboard (token excluded).";
					}
				} catch (...) {
					configIoError = true;
					configIoStatus = "Error exporting config.";
				}
			}
			ImGui::SameLine();
			if (AnimatedButton("Import Config")) {
				try {
#ifdef __ANDROID__
					std::string clip = AndroidInput::GetClipboardText();
#else
					const char* rawClip = ImGui::GetClipboardText();
					std::string clip = rawClip ? std::string(rawClip) : "";
#endif
					clip = TrimString(clip);
					nlohmann::ordered_json j = nlohmann::ordered_json::parse(clip, nullptr, false);
					if (clip.empty() || j.is_discarded() || !j.is_object()) {
						configIoError = true;
						configIoStatus = "Clipboard does not contain a valid config JSON.";
					} else {
						// Preserve local user's login credentials
						j["ItchioToken"] = State.ItchioToken;
						j["InnerslothAccountLink"] = State.InnerslothAccountLink;
						j["InnerslothAccountVerified"] = State.InnerslothAccountVerified;
						j["UseMicroGLogin"] = State.UseMicroGLogin;
						j["MicroGAccountEmail"] = State.MicroGAccountEmail;
						if (State.selectedConfig.empty()) State.selectedConfig = "default";
						auto cfgDir = getModulePath(NULL).parent_path() / "SickoMenu" / "sicko-config";
						std::error_code ec;
						std::filesystem::create_directories(cfgDir, ec);
						auto cfgPath = cfgDir / std::format("{}.json", State.selectedConfig);
						std::ofstream outFile(cfgPath);
						outFile << std::setw(4) << j << std::endl;
						outFile.close();
						State.SaveConfig();
						State.Load();
						State.Save();
						State.dpiChanged = true;
						configIoError = false;
						configIoStatus = "Imported config into '" + State.selectedConfig + "'!";
					}
				} catch (...) {
					configIoError = true;
					configIoStatus = "Error importing config.";
				}
			}
			if (!configIoStatus.empty()) {
				ImGui::TextColored(configIoError ? ImVec4(1.f, 0.3f, 0.3f, 1.f) : ImVec4(0.2f, 1.f, 0.4f, 1.f), "%s", configIoStatus.c_str());
			}

			/*if (ToggleButton("Adjust by DPI", &State.AdjustByDPI)) {
				if (!State.AdjustByDPI) {
					State.dpiScale = 1.0f;
				}
				else {
					State.dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(DirectX::window);
				}
				State.dpiChanged = true;
				State.Save();
			}*/

			/*static const std::vector<const char*> DPI_SCALING_LEVEL = {"50%", "60%", "70%", "80%", "90%", "100%", "110%", "120%", "130%", "140%", "150%", "160%", "170%", "180%", "190%", "200%", "210%", "220%", "230%", "240%", "250%", "260%", "270%", "280%", "290%", "300%"};
			
			int scaleIndex = (int(std::clamp(State.dpiScale, 0.5f, 3.0f) * 100.0f) - 50) / 5;
			if (CustomListBoxInt("Menu Scale", &scaleIndex, DPI_SCALING_LEVEL, 100 * State.dpiScale)) {
				State.dpiScale = (scaleIndex * 10 + 50) / 100.0f;
				State.dpiChanged = true;
			}*/

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			if (ImGui::InputInt("FPS", &State.GameFPS)) {
				State.GameFPS = std::clamp(State.GameFPS, 10, 100000);
			}

			ImGui::Dummy(ImVec2(1, 1) * State.dpiScale);

			if (ToggleButton("Auto-Exit Due To Low FPS", &State.LeaveDueLFPS)) {
				State.Save();
			}
			ImGui::SameLine();
			ImGui::PushItemWidth(80 * State.dpiScale);
			ImGui::InputInt("Minimum FPS", &State.minFpsThreshold);
			if (State.minFpsThreshold < 0)
				State.minFpsThreshold = 0;
			ImGui::PopItemWidth();

			ImGui::Dummy(ImVec2(5, 5) * State.dpiScale);

#ifdef _DEBUG
			if (ToggleButton("Show Debug Tab", &State.showDebugTab)) {
				State.Save();
			}
			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
#endif
			/*if (!IsHost() && !State.SafeMode && !IsNameValid(State.userName)) {
				ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.5f, 0.f, 0.f, State.MenuThemeColor.w));
				if (InputString("Username", &State.userName)) State.Save();
				ImGui::PopStyleColor();
			}
			else */InputString("Username", &State.userName);

			if (!IsNameValid(State.userName) && !IsHost() && State.SafeMode) {
				if (State.userName == "")
					ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Empty username gets detected by anticheat. This name will be ignored.");
				if (State.userName.length() > (size_t)10)
					ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Username is too long, gets detected by anticheat. This name will be ignored.");
				else if (!IsNameValid(State.userName))
					ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Username contains characters blocked by anticheat. This name will be ignored.");
				else
					ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Username gets detected by anticheat. This name will be ignored.");
			}

			// you can only join a lobby if you have the same name as what your requested name is, when trying to join it
			if (IsNameValid(State.userName) && (!State.SafeMode ||
				State.CurrentScene == "MatchMaking" || State.CurrentScene == "MainMenu" || State.CurrentScene == "Tutorial" || State.CurrentScene == "HowToPlay")) {
				if (AnimatedButton("Set as Account Name")) {
					SetPlayerName(State.userName);
					LOG_INFO("Successfully set account name to \"" + State.userName + "\"");
				}
			}

			if (/*IsNameValid(State.userName) || IsHost() || */!State.SafeMode) {
				if (IsInGame() || IsInLobby()) ImGui::SameLine();
				if ((IsInGame() || IsInLobby()) && AnimatedButton("Set Name")) {
					if (IsInGame())
						State.rpcQueue.push(new RpcSetName(State.userName));
					else if (IsInLobby())
						State.lobbyRpcQueue.push(new RpcSetName(State.userName));
					LOG_INFO("Successfully set in-game name to \"" + State.userName + "\"");
				}
				if (IsInGame() || IsInLobby()) ImGui::SameLine();
				if (ToggleButton("Automatically Set Name", &State.SetName)) {
					State.Save();
				}
			}

			InputString("Custom Code", &State.customCode);

			if (ToggleButton("Replace Streamer Mode Lobby Code", &State.HideCode)) {
				State.Save();
			}
			ImGui::SameLine();
			if (ToggleButton("RGB Lobby Code", &State.RgbLobbyCode)) {
				State.Save();
			}

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			ImGui::Dummy(ImVec2(7, 7) * State.dpiScale);
			ImGui::Separator();
			ImGui::Dummy(ImVec2(7, 7) * State.dpiScale);

			static float timer = 0.0f;
			static bool CosmeticsNotification = false;

			if (ToggleButton("Unlock Cosmetics", &State.UnlockCosmetics)) {
				State.Save();
				CosmeticsNotification = true;
				timer = static_cast<float>(ImGui::GetTime());
			}

			if (CosmeticsNotification) {
				float currentTime = static_cast<float>(ImGui::GetTime());
				if (currentTime - timer < 5.0f) {
					ImGui::SameLine();
					if (State.UnlockCosmetics)
						ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.0f, 1.0f), "Cosmetics Are Unlocked!");
					else
						ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Cosmetics Are Locked!");
				}
				else {
					CosmeticsNotification = false;
				}
			}

#ifndef __ANDROID__
			if (Achievements::IsSupported())
			{
				ImGui::SameLine();
				if (AnimatedButton("Unlock All Achievements"))
					State.unlockAllAchievements = true;
			}
#endif

			if (ToggleButton("Allow other mod users to see you're using SickoMenu", &State.ModDetection)) State.Save();
			/*ImGui::SameLine();
			if (CustomListBoxInt(" ", &State.BroadcastedMod, MODS, 100.f * State.dpiScale)) State.Save();*/
		}
		if (openSpoofing) {
			/*if (ToggleButton("Spoof Guest Account", &State.SpoofGuestAccount)) {
				State.Save();
			}
			if (State.SpoofGuestAccount) {
				ImGui::SameLine();
				if (ToggleButton("Use Custom Guest Friend Code", &State.UseNewFriendCode)) {
					State.Save();
				}
				if (State.UseNewFriendCode) {
					if (InputString("Guest Friend Code", &State.NewFriendCode)) {
						State.Save();
					}
					ImGui::Text("Guest friend code should be <= 10 characters long and cannot have a hashtag.");
				}
				ImGui::TextColored(ImVec4(0.f, 1.f, 0.f, 1.f), "Pro Tip: You can bypass the free chat restriction using a space after your custom friend");
				ImGui::TextColored(ImVec4(0.f, 1.f, 0.f, 1.f), "code!");
			}*/
			/*if (AnimatedButton("Force Login as Guest")) {
				State.ForceLoginAsGuest = true;
			}*/
			if (ToggleButton("Spoof Guest Account (Quick Chat ONLY)", &State.SpoofGuestAccount)) {
				State.Save();
			}
			if (ToggleButton("Use Custom Friend Code (For New/Guest Account ONLY)", &State.UseNewFriendCode)) {
				State.Save();
			}
			if (State.UseNewFriendCode) {
				ImGui::SetNextItemWidth(150 * State.dpiScale); // Adjust the width of the input box

				bool isFriendCodeValid = State.NewFriendCode.find(" ") == std::string::npos && State.NewFriendCode.length() <= 10;
				if (!isFriendCodeValid) ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.5f, 0.f, 0.f, State.MenuThemeColor.w));
				InputString("Friend Code (For New/Guest Account ONLY)", &State.NewFriendCode);
				if (!isFriendCodeValid) ImGui::PopStyleColor();

				auto friendCodeValidText = "This new friend code should be <= 10 characters long and cannot have spaces.\nLeave this blank to generate a random friend code.";
				if (isFriendCodeValid) ImGui::Text(friendCodeValidText);
				else ImGui::TextColored(ImVec4(1.f, 0.f, 0.f, 1.f), friendCodeValidText);

				if (State.SpoofGuestAccount)
					ImGui::TextColored(ImVec4(1.f, 0.f, 0.f, 1.f), "Note: Other players cannot see your guest account's friend code in game.");
			}
			if (ToggleButton("Spoof Level", &State.SpoofLevel)) {
				State.Save();
			}
			if (State.SpoofLevel) {
				ImGui::SameLine();
				ImGui::SetNextItemWidth(120.f * State.dpiScale);
				ImGui::InputInt("Level", &State.FakeLevel);

				if (State.SafeMode && (State.FakeLevel <= 0 || State.FakeLevel > 100001))
					ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Level will be detected by anticheat, your level will be between 0 and 100001.");
			}

			if (ToggleButton("Spoof Platform", &State.SpoofPlatform)) {
				State.Save();
			}
			if (State.SpoofPlatform) {
				ImGui::SameLine();
				if (CustomListBoxIntColored("Platform", &State.FakePlatform, PLATFORMS, 225.0F, ImVec4(0.f, 0.f, 0.f, 0.f), 0, " ", PLATFORM_NAMES_COLOR, IM_ARRAYSIZE(PLATFORM_NAMES_COLOR)))
					State.Save();
			}

			if (State.FakePlatform == 9) {
				if (ToggleButton("Spoof PSN Platform ID", &State.SpoofPsnId)) {
					State.Save();
				}
				if (State.SpoofPsnId)
				{
					ImGui::SameLine();
					ImGui::SetNextItemWidth(150 * State.dpiScale);
					ImGui::InputScalar("Fake PSN ID", ImGuiDataType_U64, &State.FakePsnId);

					if (AnimatedButton("Random PSN ID")) {
						GeneratePlatformId();
					}
				}
			}

			if (State.FakePlatform == 8) {
				if (ToggleButton("Spoof Xbox Platform ID", &State.SpoofXboxId)) {
					State.Save();
				}
				if (State.SpoofXboxId)
				{
					ImGui::SameLine();
					ImGui::SetNextItemWidth(150 * State.dpiScale);
					ImGui::InputScalar("Fake Xbox ID", ImGuiDataType_U64, &State.FakeXboxId);

					if (AnimatedButton("Random Xbox ID")) {
						GeneratePlatformId();
					}
				}
			}

			if (ToggleButton("Spoof Platform Name", &State.SpoofPlName)) {
				State.Save();
			}
			if (State.SpoofPlName)
			{
				ImGui::SameLine();
				ImGui::SetNextItemWidth(150 * State.dpiScale);
				InputString("Platform Name", &State.FakePlName);
			}

			static bool dhaWarnState = false;

			if (!dhaWarnState && ToggleButton("Reduce Anticheat While Hosting (+25 Mode)", &State.DisableHostAnticheat)) {
				if (State.DisableHostAnticheat) {
					dhaWarnState = true;
					State.DisableHostAnticheat = false;
				}
				else State.Save();

				if (!State.DisableHostAnticheat && State.BattleRoyale) {
					State.BattleRoyale = false;
					State.GameMode = 0;
				}
			}

			if (dhaWarnState) {
				BoldText("Warning", ImVec4(1.f, 0.f, 0.f, 1.f));
				ImGui::Text("By turning on Reduce Anticheat While Hosting (+25 Mode),");
				ImGui::Text("your lobby can ONLY be discovered by other users with mods,");
				ImGui::Text("or users with the lobby code.");
				ImGui::Text(" ");
				ImGui::Text("Your lobby will now have a reduced anticheat for everyone,");
				ImGui::Text("meaning anyone can perform most actions that are usually detected");
				ImGui::Text("by the anticheat!");
				ImGui::Text(" ");
				ImGui::Text("Are you sure that you want to turn it on?");

				if (ColoredButton(ImVec4(0.f, 1.f, 0.f, 1.f), "Yes")) {
					dhaWarnState = false;
					State.DisableHostAnticheat = true;
					State.Save();
				}
				ImGui::SameLine();
				if (ColoredButton(ImVec4(1.f, 0.f, 0.f, 1.f), "No")) {
					dhaWarnState = false;
				}
			}

			static bool cssWarnState = false;

			if (!cssWarnState && ToggleButton("Custom Server Settings", &State.UseCustomServer)) {
				if (State.UseCustomServer) {
					cssWarnState = true;
					State.UseCustomServer = false;
				}
				else {
					State.Save();
				}
			}

			if (cssWarnState) {
				BoldText("Warning", ImVec4(1.f, 0.f, 0.f, 1.f));
				ImGui::Text("\"Custom Server Settings\" feature forces all newly created lobbies");
				ImGui::Text("to use specified Innersloth IP address and port of the server.");
				ImGui::Text(" ");
				ImGui::Text("Last 4 letters of the lobby code are automatically generated");
				ImGui::Text("based on the IP address and port you set.");
				ImGui::Text(" ");
				ImGui::Text("While active, you cannot join other servers or use the");
				ImGui::Text("\"Reduce Anticheat While Hosting (+25 Mode)\" feature.");
				ImGui::Text(" ");
				ImGui::Text("To find the required IP and port, enable \"Show Lobby Info\"");
				ImGui::Text("and check lobbies in Matchmaking.");
				ImGui::Text(" ");
				ImGui::Text("Are you sure you want to enable this?");

				if (ColoredButton(ImVec4(0.f, 1.f, 0.f, 1.f), "Yes")) {
					cssWarnState = false;
					State.UseCustomServer = true;
					State.Save();
				}
				ImGui::SameLine();
				if (ColoredButton(ImVec4(1.f, 0.f, 0.f, 1.f), "No")) {
					cssWarnState = false;
				}
			}

			if (State.UseCustomServer) {
				static char ipBuffer[128] = "";

				if (ipBuffer[0] == '\0' && !State.CustomServerIp.empty()) {
					strncpy_s(ipBuffer, State.CustomServerIp.c_str(), sizeof(ipBuffer));
				}

				if (ImGui::InputText("Server IP", ipBuffer, sizeof(ipBuffer))) {
					State.CustomServerIp = ipBuffer;
				}

				int port = static_cast<int>(State.CustomServerPort);
				if (ImGui::InputInt("Server Port", &port, 1, 100)) {
					if (port < 1) port = 1;
					if (port > 65535) port = 65535;
					State.CustomServerPort = static_cast<uint16_t>(port);
				}
			}

			ImGui::Spacing();

			if (ToggleButton("Force DTLS", &State.ForceDTLS)) {
				State.Save();
			}
			/*if (State.DisableHostAnticheat) {
				BoldText("Warning (+25 Mode)", ImVec4(1.f, 0.f, 0.f, 1.f));
				BoldText("With this option enabled, you can only find public lobbies with +25 enabled.");
				BoldText("You may not find any public lobbies in the game listing due to this.");
				BoldText("This is intended behaviour, do NOT report it as a bug.");
			}*/
			/*if (ToggleButton("Spoof Among Us Version", &State.SpoofAUVersion))
				State.Save();
			if (State.SpoofAUVersion) {
				ImGui::SameLine();
				if (CustomListBoxInt("Version", &State.FakeAUVersion, AUVERSIONS))
					State.Save();
			}*/
		}

		if (openCustomization) {
			if (ToggleButton("Hide Watermark", &State.HideWatermark)) {
				State.Save();
				ReloadCurrentSceneIfNeeded();
			}
			ImGui::SameLine();
			if (ToggleButton("Hide Mod Stamp", &State.HideModStamp)) {
				State.Save();
			}

			if (!State.GradientMenuTheme) {
				if (ImGui::ColorEdit3("Menu Theme Color", (float*)&State.MenuThemeColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview)) {
					State.Save();
				}
			}
			else {
				if (ImGui::ColorEdit3("Gradient Color 1", (float*)&State.MenuGradientColor1, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview)) {
					State.Save();
				}
				ImGui::SameLine();
				if (ImGui::ColorEdit3("Gradient Color 2", (float*)&State.MenuGradientColor2, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview)) {
					State.Save();
				}
			}
			ImGui::SameLine();
			if (ToggleButton("Gradient Theme", &State.GradientMenuTheme))
				State.Save();

			if (ToggleButton("Match Background with Theme", &State.MatchBackgroundWithTheme)) {
				State.Save();
			}
			ImGui::SameLine();
			if (ToggleButton("RGB Menu Theme", &State.RgbMenuTheme)) {
				State.Save();
			}
			ImGui::SameLine();
			if (AnimatedButton("Reset Menu Theme"))
			{
				State.MenuThemeColor = ImVec4(1.f, 0.f, 0.424f, State.MenuThemeColor.w);
				State.GradientMenuTheme = false;
				State.RgbMenuTheme = false;
				State.MatchBackgroundWithTheme = false;
				State.Save();
			}

			SteppedSliderFloat("Opacity", (float*)&State.MenuThemeColor.w, 0.1f, 1.f, 0.01f, "%.2f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_NoInput);

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			if (ToggleButton("Dark Game Theme", &State.DarkMode)) {
				State.Save();
				State.MIG_ThemeChanged = true;
				ReloadCurrentSceneIfNeeded();
			}
			ImGui::SameLine();
			if (ToggleButton("Custom Game Theme", &State.CustomGameTheme)) {
				State.Save();
				State.MIG_ThemeChanged = true;
			}

			if (State.CustomGameTheme) {
				if (ImGui::ColorEdit3("Background Color", (float*)&State.GameBgColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview)) {
					State.Save();
					State.MIG_ThemeChanged = true;
				}
				ImGui::SameLine();
				if (ImGui::ColorEdit3("Text Color", (float*)&State.GameTextColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview))
					State.Save();
			}
			if (ToggleButton("Change Chat Font", &State.ChatFont)) {
				State.Save();
			}
			if (State.ChatFont) {
				ImGui::SameLine();
				if (CustomListBoxInt("", &State.ChatFontType, FONTS, 160.f * State.dpiScale)) {
					State.Save();
				}
			}

			ImGui::Dummy(ImVec2(4, 4)* State.dpiScale);

			ImGui::Text("Show/Hide Next to Ping:");
			if (ToggleButton("Show FPS", &State.ShowFps)) {
				State.Save();
			}
			ImGui::SameLine();
			if (ToggleButton("Show Time", &State.ShowTime)) {
				State.Save();
			}

			if (State.ShowTime) {
				static int hours = State.TimeOffsetMinutes / 60, minutes = State.TimeOffsetMinutes % 60;
				static int timeOffsetChoice = State.NegativeTimeOffset;
				ImGui::Text("Time Offset (from UTC)");
				ImGui::SameLine();
				if (CustomListBoxInt("  ", &timeOffsetChoice, TIME_OFFSETS, 20.f * State.dpiScale)) {
					State.NegativeTimeOffset = (bool)timeOffsetChoice;
					State.Save();
				}
				ImGui::SameLine();
				// there can only be 1440 minutes in a day
				ImGui::SetNextItemWidth(60 * State.dpiScale);
				if (ImGui::InputInt("  :", &hours)) {
					hours = std::clamp(hours, 0, 23);
					State.TimeOffsetMinutes = hours * 60 + minutes;
					hours = State.TimeOffsetMinutes / 60, minutes = State.TimeOffsetMinutes % 60;
				}
				ImGui::SameLine();
				ImGui::SetNextItemWidth(60 * State.dpiScale);
				if (ImGui::InputInt("   ", &minutes)) {
					minutes = std::clamp(minutes, 0, 59);
					State.TimeOffsetMinutes = hours * 60 + minutes;
					hours = State.TimeOffsetMinutes / 60, minutes = State.TimeOffsetMinutes % 60;
				}
			}

			if (ImGui::CollapsingHeader("Time Format")) {
				ImGui::Text(("Time Preview: " +
					GetTimeString(State.UseLeadingZeroForHours, State.ShowSeconds)).c_str());

				if (ToggleButton("Use 12-Hour Format", &State.Use12HourFormat)) State.Save();

				if (ToggleButton("Use Leading Zero for Hours", &State.UseLeadingZeroForHours)) State.Save();

				if (ToggleButton("Show Seconds", &State.ShowSeconds)) State.Save();

				if (State.Use12HourFormat) {
					ImGui::SetNextItemWidth(100 * State.dpiScale);
					InputString("AM String", &State.AmString);
					ImGui::SameLine();
					ImGui::SetNextItemWidth(100 * State.dpiScale);
					InputString("PM String", &State.PmString);
				}
			}

			ImGui::Dummy(ImVec2(4, 4)* State.dpiScale);

			if (ImGui::CollapsingHeader("GUI")) {
				if (ToggleButton("Light Mode", &State.LightMode)) State.Save();
				ImGui::SameLine();
				if (ToggleButton("Show UI Borders", &State.ShowUiBorders)) State.Save();

#ifdef __ANDROID__
				if (ToggleButton("Low-End Device Mode", &State.LowEndMode)) {
					if (State.LowEndMode) {
						State.DisableAnimations = true;
					}
					State.dpiChanged = true;
					State.Save();
				}
				if (SteppedSliderFloat("Menu DPI (Sharpness)", &State.MenuFontDpi, 1.0f, 3.0f, 0.25f, "%.2fx", ImGuiSliderFlags_NoInput)) {
					State.MenuFontDpi = std::clamp(State.MenuFontDpi, 1.0f, 3.0f);
					State.dpiChanged = true;
					State.Save();
				}
				ImGui::SameLine();
				if (AnimatedButton("Reset DPI")) {
					State.MenuFontDpi = 2.0f;
					State.dpiChanged = true;
					State.Save();
				}

				if (SteppedSliderFloat("Game Resolution", &State.GameResolutionScale, 0.5f, 2.5f, 0.05f, "%.2fx", ImGuiSliderFlags_NoInput)) {
					State.GameResolutionScale = std::clamp(State.GameResolutionScale, 0.5f, 2.5f);
				}
				if (State.NativeScreenWidth > 0 && State.NativeScreenHeight > 0) {
					int32_t tw = static_cast<int32_t>(std::round(State.NativeScreenWidth * State.GameResolutionScale));
					int32_t th = static_cast<int32_t>(std::round(State.NativeScreenHeight * State.GameResolutionScale));
					if (tw > 4096 || th > 2160) {
						float down = std::min(4096.0f / static_cast<float>(tw), 2160.0f / static_cast<float>(th));
						tw = static_cast<int32_t>(std::round(tw * down));
						th = static_cast<int32_t>(std::round(th * down));
					}
					tw &= ~1;
					th &= ~1;
					ImGui::TextDisabled("Target: %dx%d (Native: %dx%d)", tw, th, State.NativeScreenWidth, State.NativeScreenHeight);

					auto setTargetHeight = [](float desiredH) {
						if (State.NativeScreenHeight > 0) {
							State.GameResolutionScale = std::clamp(desiredH / static_cast<float>(State.NativeScreenHeight), 0.5f, 2.5f);
							State.PendingResolutionApply = true;
							State.Save();
						}
					};
					if (AnimatedButton("720p")) setTargetHeight(720.0f);
					ImGui::SameLine();
					if (AnimatedButton("1080p")) setTargetHeight(1080.0f);
					ImGui::SameLine();
					if (AnimatedButton("1440p")) setTargetHeight(1440.0f);
					ImGui::SameLine();
					if (AnimatedButton("4K")) setTargetHeight(2160.0f);
					ImGui::SameLine();
					if (AnimatedButton("Native")) {
						State.GameResolutionScale = 1.0f;
						State.PendingResolutionApply = true;
						State.Save();
					}
				}
				if (AnimatedButton("Apply Resolution")) {
					State.PendingResolutionApply = true;
					State.Save();
				}
#else
				ImGui::SetNextItemWidth(50 * State.dpiScale);
				if (ImGui::InputFloat("Menu Scale", &State.dpiScale)) {
					State.dpiScale = std::clamp(State.dpiScale, 0.5f, 3.f);
					State.dpiChanged = true;
				}
#endif
				if (ToggleButton("Disable Animations", &State.DisableAnimations))
					State.Save();
				if (ImGui::InputFloat("Animation Speed", &State.AnimationSpeed)) {
					if (State.AnimationSpeed <= 0) State.AnimationSpeed = 1.f;
				}
				SteppedSliderFloat("Rounding Radius Multiplier", &State.RoundingRadiusMultiplier, 0.f, 2.f, 0.01f, "%.2f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_NoInput);

				ImGui::Text("Toast Notification Alignment:");
				ImGui::SameLine();
				static int toastsOnTopSelector = (int)State.ToastsOnTop;
				if (CustomListBoxInt(" ", &toastsOnTopSelector, { "Bottom", "Top" }, 50.f * State.dpiScale)) {
					State.ToastsOnTop = (bool)toastsOnTopSelector;
					State.Save();
				}
				ImGui::SameLine();
				if (CustomListBoxInt("    ", &State.ToastPositionX, { "Left", "Center", "Right" }, 50.f * State.dpiScale)) {
					State.Save();
				}

				ImGui::SetNextItemWidth(60.f * State.dpiScale);
				if (ImGui::InputInt("Max Toasts to Show at Once", &State.MaxToasts)) {
					State.MaxToasts = std::clamp(State.MaxToasts, 1, 6);
				}

				SteppedSliderFloat("Time to Show Toasts For", &State.ToastMaxDuration, 0.5f, 10.0f, 0.5f, "%.1f s", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_NoInput);
#ifdef __ANDROID__
				ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
				ImGui::Separator();
				ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
				BoldText("Floating Mod Logo");
				if (SteppedSliderFloat("Logo Scale", &State.FloatingToggleScale, 0.5f, 2.0f, 0.05f, "%.2fx", ImGuiSliderFlags_NoInput)) {
					State.Save();
				}
				if (SteppedSliderFloat("Logo Opacity", &State.FloatingToggleOpacity, 0.2f, 1.0f, 0.05f, "%.2f", ImGuiSliderFlags_NoInput)) {
					State.Save();
				}
				if (ToggleButton("Lock Logo Position", &State.FloatingToggleLocked)) {
					State.Save();
				}
				ImGui::SameLine();
				if (AnimatedButton("Reset Logo")) {
					State.FloatingToggleResetRequested = true;
				}
#endif
			}

			if (ImGui::CollapsingHeader("Role Colors")) {
				ImGui::ColorEdit4("Crewmate", (float*)&State.CrewmateColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(150.f * State.dpiScale);
				ImGui::ColorEdit4("Scientist", (float*)&State.ScientistColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(300.f * State.dpiScale);
				ImGui::ColorEdit4("Engineer", (float*)&State.EngineerColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				
				ImGui::ColorEdit4("Noisemaker", (float*)&State.NoisemakerColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(150.f * State.dpiScale);
				ImGui::ColorEdit4("Tracker", (float*)&State.TrackerColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(300.f * State.dpiScale);
				ImGui::ColorEdit4("Detective", (float*)&State.DetectiveColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);

				ImGui::ColorEdit4("Judge", (float*)&State.JudgeColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(150.f * State.dpiScale);
				ImGui::ColorEdit4("Impostor", (float*)&State.ImpostorColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(300.f * State.dpiScale);
				ImGui::ColorEdit4("Shapeshifter", (float*)&State.ShapeshifterColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				
				ImGui::ColorEdit4("Phantom", (float*)&State.PhantomColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(150.f * State.dpiScale);
				ImGui::ColorEdit4("Viper", (float*)&State.ViperColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(300.f * State.dpiScale);
				ImGui::ColorEdit4("Impostor Ghost", (float*)&State.ImpostorGhostColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				
				ImGui::ColorEdit4("Guardian Angel", (float*)&State.GuardianAngelColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(150.f * State.dpiScale);
				ImGui::ColorEdit4("Influencer", (float*)&State.InfluencerColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(300.f * State.dpiScale);
				ImGui::ColorEdit4("Crewmate Ghost", (float*)&State.CrewmateGhostColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);

				if (AnimatedButton("Reset Role Colors")) {
					State.CrewmateGhostColor = ImVec4(0.482f, 0.741f, 0.580f, 0.5f);
					State.CrewmateColor = ImVec4(0.071f, 0.984f, 0.996f, 1.f);
					State.EngineerColor = ImVec4(0.043f, 0.506f, 0.780f, 1.f);
					State.GuardianAngelColor = ImVec4(0.129f, 0.737f, 0.988f, 0.5f);
					State.ScientistColor = ImVec4(0.318f, 0.067f, 0.835f, 1.f);
					State.ImpostorColor = ImVec4(0.898f, 0.118f, 0.267f, 1.f);
					State.ShapeshifterColor = ImVec4(0.839f, 0.60f, 0.227f, 1.f);
					State.ImpostorGhostColor = ImVec4(0.671f, 0.384f, 0.553f, 0.5f);
					State.NoisemakerColor = ImVec4(0.212f, 0.898f, 0.180f, 1.f);
					State.TrackerColor = ImVec4(0.737f, 0.235f, 0.863f, 1.f);
					State.PhantomColor = ImVec4(0.443f, 0.235f, 0.075f, 1.f);
					State.DetectiveColor = ImVec4(0.718f, 0.678f, 0.980f, 1.f);
					State.ViperColor = ImVec4(1.0f, 0.937f, 0.455f, 1.f);
					State.JudgeColor = ImVec4(0.0f, 0.588f, 0.204f, 1.f);
					State.InfluencerColor = ImVec4(0.486f, 0.f, 0.596f, 0.5f);
					State.Save();
				}
			}

			if (ImGui::CollapsingHeader("Other Colors")) {
				ImGui::ColorEdit4("Lobby Host", (float*)&State.HostColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(150.f * State.dpiScale);
				ImGui::ColorEdit4("Player ID", (float*)&State.PlayerIdColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(300.f * State.dpiScale);
				ImGui::ColorEdit4("Player Level", (float*)&State.LevelColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);

				ImGui::ColorEdit4("Platform", (float*)&State.PlatformColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(150.f * State.dpiScale);
				ImGui::ColorEdit4("Mod Usage", (float*)&State.ModUsageColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(300.f * State.dpiScale);
				ImGui::ColorEdit4("Name-Checker", (float*)&State.NameCheckerColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);

				ImGui::ColorEdit4("Friend Code", (float*)&State.FriendCodeColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(150.f * State.dpiScale);
				ImGui::ColorEdit4("Dater Names", (float*)&State.DaterNamesColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				ImGui::SameLine(300.f * State.dpiScale);
				ImGui::ColorEdit4("Lobby Code", (float*)&State.LobbyCodeColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);
				
				ImGui::ColorEdit4("Lobby Age", (float*)&State.AgeColor, ImGuiColorEditFlags__OptionsDefault | ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreview);

				if (AnimatedButton("Reset Other Colors")) {
					State.HostColor = ImVec4(1.f, 0.73f, 0.f, 1.f);
					State.PlayerIdColor = ImVec4(1.f, 0.f, 0.f, 1.f);
					State.LevelColor = ImVec4(0.f, 1.f, 0.f, 1.f);
					State.PlatformColor = ImVec4(0.73f, 0.f, 1.f, 1.f);
					State.ModUsageColor = ImVec4(1.f, 0.73f, 0.f, 1.f);
					State.NameCheckerColor = ImVec4(1.f, 0.67f, 0.f, 1.f);
					State.FriendCodeColor = ImVec4(0.2f, 0.6f, 1.f, 1.f);
					State.DaterNamesColor = ImVec4(1.f, 0.f, 0.f, 1.f);
					State.LobbyCodeColor = ImVec4(1.f, 0.73f, 0.f, 1.f);
					State.AgeColor = ImVec4(0.f, 1.f, 0.f, 1.f);
					State.Save();
				}
			}
		}

		if (openKeybinds) {
#ifdef __ANDROID__
			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
			BoldText("Floating HUD Buttons");
			ImGui::TextWrapped("Enable quick-access buttons on your screen. Drag any button to move it, or lock positions below.");
			ImGui::Dummy(ImVec2(6, 6) * State.dpiScale);

			if (ToggleButton("Enable HUD Buttons", &State.HudButtonsEnabled)) {
				State.Save();
			}
			ImGui::SameLine();
			if (ToggleButton("Lock Positions", &State.HudButtonsLocked)) {
				State.Save();
			}
			ImGui::SameLine();
			if (AnimatedButton("Reset Positions")) {
				State.HudButtonsResetRequested = true;
			}

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);
			if (SteppedSliderFloat("Button Scale", &State.HudButtonScale, 0.7f, 1.8f, 0.05f, "%.2fx", ImGuiSliderFlags_NoInput)) {
				State.Save();
			}
			if (SteppedSliderFloat("Button Opacity", &State.HudButtonOpacity, 0.3f, 1.0f, 0.05f, "%.2f", ImGuiSliderFlags_NoInput)) {
				State.Save();
			}

			ImGui::Dummy(ImVec2(6, 6) * State.dpiScale);
			ImGui::Separator();
			ImGui::Dummy(ImVec2(6, 6) * State.dpiScale);

			struct HudToggleDef { int bit; const char* name; };
			static constexpr HudToggleDef kHudToggles[] = {
				{ 0,  "NoClip" },
				{ 1,  "Zoom" },
				{ 2,  "Freecam" },
				{ 3,  "Show/Hide Radar" },
				{ 4,  "Show/Hide Console" },
				{ 5,  "Show/Hide Replay" },
				{ 6,  "Always Show Chat" },
				{ 7,  "Read Ghost Messages" },
				{ 8,  "Disable HUD" },
				{ 9,  "Repair All Sabotages" },
				{ 10, "Complete All Tasks" },
				{ 11, "Close All Doors" },
				{ 12, "Close Current Room Door" },
				{ 13, "Confuse Now" },
				{ 14, "Reset Appearance" },
				{ 15, "Cancel Start Game" },
				{ 16, "Leave Game" },
				{ 17, "Panic Mode" },
			};

			for (int i = 0; i < static_cast<int>(sizeof(kHudToggles) / sizeof(kHudToggles[0])); ++i) {
				bool enabled = (State.HudButtonsMask & (1u << kHudToggles[i].bit)) != 0;
				if (ToggleButton(kHudToggles[i].name, &enabled)) {
					if (enabled) State.HudButtonsMask |= (1u << kHudToggles[i].bit);
					else State.HudButtonsMask &= ~(1u << kHudToggles[i].bit);
					State.Save();
				}
				if (i % 2 == 0) {
					ImGui::SameLine(240.f * State.dpiScale);
				}
			}
#else
			State.KeybindsBeingEdited = false; // This should not stay on permanently

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_Menu));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Show/Hide Menu");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_Console));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Show/Hide Console");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_Radar));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Show/Hide Radar");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_Replay));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Show/Hide Replay");

			ImGui::Dummy(ImVec2(4, 4)* State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_ChatAlwaysActive));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Toggle Always Show Chat Button");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_ReadGhostMessages));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Read Ghost Messages");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_Sicko));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Panic Mode");

			ImGui::Dummy(ImVec2(4, 4)* State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Leave_Game));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Leave Game");

			ImGui::Dummy(ImVec2(4, 4)* State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_Hud));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Enable/Disable HUD");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_Freecam));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Freecam");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_Zoom));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Zoom");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_Noclip));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("NoClip");

			/*ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Toggle_Autokill));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Autokill");*/

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Reset_Appearance));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Reset Appearance");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Randomize_Appearance));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Confuse Now");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Repair_Sabotage));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Repair All Sabotages");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Close_All_Doors));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Close All Doors");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Close_Current_Room_Door));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Close Current Room Door");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Complete_Tasks));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Complete All Tasks");

			ImGui::Dummy(ImVec2(4, 4) * State.dpiScale);

			CheckKeybindEdit(HotKey(State.KeyBinds.Cancel_Start));
			ImGui::SameLine(100 * State.dpiScale);
			ImGui::Text("Cancel Start Game");
#endif
		}
		ImGui::EndChild();
		ImGui::EndChild();
	}
}
