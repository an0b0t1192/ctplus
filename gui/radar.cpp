#include "pch-il2cpp.h"
#include "radar.hpp"
#include "DirectX.h"
#include "utility.h"
#include "state.hpp"
#include "gui-helpers.hpp"
#ifdef __ANDROID__
#include <mutex>
#endif

namespace Radar {
#ifdef __ANDROID__
	struct RadarPlayerSnap {
		Vector2 pos;
		ImU32 color;
		ImU32 statusColor;
		bool isImpostorHighlight;
		bool isDead;
	};
	struct RadarBodySnap {
		Vector2 pos;
		ImU32 color;
	};
	static std::mutex g_radarSnapMtx;
	static std::vector<RadarPlayerSnap> g_radarPlayers;
	static std::vector<RadarBodySnap> g_radarBodies;
#endif
	ImU32 GetRadarPlayerColor(NetworkedPlayerInfo* playerData) {
		auto outfit = GetPlayerOutfit(playerData);
		if (outfit == NULL) return ImU32(0);

		return ImGui::ColorConvertFloat4ToU32(AmongUsColorToImVec4((GetPlayerColor(outfit->fields.ColorId))));
	}

	ImU32 GetRadarPlayerColorStatus(NetworkedPlayerInfo* playerData) {
		if (State.RevealRoles && playerData->fields.Role != nullptr)
			return ImGui::ColorConvertFloat4ToU32(AmongUsColorToImVec4(GetRoleColor(playerData->fields.Role)));
		else if (playerData->fields.IsDead)
			return ImGui::ColorConvertFloat4ToU32(AmongUsColorToImVec4(app::Palette__TypeInfo->static_fields->HalfWhite));
		else
			return ImGui::ColorConvertFloat4ToU32(ImVec4(0, 0, 0, 0));
	}

	void SquareConstraint(ImGuiSizeCallbackData* data)
	{
		data->DesiredSize = ImVec2(data->DesiredSize.x, data->DesiredSize.y);
	}

	void OnClick() {
		ImVec2 mouse = ImGui::GetMousePos();
		ImVec2 winpos = ImGui::GetWindowPos();
		ImVec2 winsize = ImGui::GetWindowSize();

		const auto& map = maps[(size_t)State.mapType];
		float xOffset = getMapXOffsetSkeld(map.x_offset) + (float)State.RadarExtraWidth;
		float yOffset = map.y_offset + (float)State.RadarExtraHeight;

		Vector2 target = {
			((mouse.x - winpos.x) / State.dpiScale - xOffset) / map.scale,
			(((mouse.y - winpos.y) / State.dpiScale - yOffset) * -1.F) / map.scale
		};

		if (mouse.x < winpos.x
			|| mouse.x > winpos.x + winsize.x
			|| mouse.y < winpos.y
			|| mouse.y > winpos.y + winsize.y)
			return;

		if (State.ShowRadar_RightClickTP) {
#ifdef __ANDROID__
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				if (State.TeleportEveryone && !State.SafeMode) {
					for (auto player : GetAllPlayerControl()) {
						State.rpcQueue.push(new RpcForceSnapTo(player, target));
					}
				} else {
					State.rpcQueue.push(new RpcSnapTo(target));
				}
			}
#else
			if (!ImGui::IsKeyPressed(VK_SHIFT) && !ImGui::IsKeyDown(VK_SHIFT) && !ImGui::IsKeyDown(VK_CONTROL) && (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Right))) {
				static int tpDelay = 0;

				if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) State.rpcQueue.push(new RpcSnapTo(target));
				else if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
					if (tpDelay <= 0) {
						State.rpcQueue.push(new RpcSnapTo(target));
						tpDelay = int(0.1 * GetFps());
					}
					else tpDelay--;
				}
			}
			if (State.TeleportEveryone && !(ImGui::IsKeyDown(VK_CONTROL) || ImGui::IsKeyDown(VK_SHIFT)) && (ImGui::IsKeyPressed(0x12) || ImGui::IsKeyDown(0x12)) && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
				for (auto player : GetAllPlayerControl()) {
					State.rpcQueue.push(new RpcForceSnapTo(player, target));
				}
			}
#endif
		}

#ifdef __ANDROID__
		if (IsInGame() && State.ShowRadar_ShiftLeftClickClosesRoomDoor && !State.ShowRadar_RightClickTP &&
			ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			State.rpcQueue.push(new RpcCloseDoorsOfType(GetSystemTypes(target), false));
			LOG_DEBUG(std::format("Attempting to close door for room {}", (int)GetSystemTypes(target)));
		}
#else
		if (IsInGame() && State.ShowRadar_ShiftLeftClickClosesRoomDoor &&
			ImGui::IsKeyDown(VK_SHIFT) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			State.rpcQueue.push(new RpcCloseDoorsOfType(GetSystemTypes(target), false));
			LOG_DEBUG(std::format("Attempting to close door for room {}", (int)GetSystemTypes(target)));
		}
#endif
	}

	void Init() {
		ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, FLT_MAX), SquareConstraint);
		ImGui::SetNextWindowBgAlpha(0.F);
	}

	bool init = false;
	void Render() {
#ifdef __ANDROID__
		const float origDpi = State.dpiScale;
		State.dpiScale = origDpi * 0.72f;
#endif
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);

		if (!init)
			Radar::Init();

		const auto& map = maps[(size_t)State.mapType];
		ImGui::SetNextWindowSize(ImVec2((float)map.mapImage.imageWidth * 0.5F + 10.F + 2.f * State.RadarExtraWidth, (float)map.mapImage.imageHeight * 0.5f + 10.f + 2.f * State.RadarExtraHeight) * State.dpiScale, ImGuiCond_None);

		if (State.LockRadar || (IsInGame() && State.ShowRadar_ShiftLeftClickClosesRoomDoor &&
			ImGui::IsKeyDown(VK_SHIFT)))
			ImGui::Begin("Radar", &State.ShowRadar, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMouseInputs);
		else
			ImGui::Begin("Radar", &State.ShowRadar, ImGuiWindowFlags_NoDecoration);

		ImVec2 windowMin = ImGui::GetWindowPos();
		ImVec2 windowMax = windowMin + ImGui::GetWindowSize();
		ImGuiIO& io = ImGui::GetIO();
		bool mouseOverRadar = io.MousePos.x >= windowMin.x && io.MousePos.x <= windowMax.x &&
			io.MousePos.y >= windowMin.y && io.MousePos.y <= windowMax.y;
		State.HoveringOverAnyWindowButRadar = ImGui::GetIO().WantCaptureMouse && !mouseOverRadar;

		// unfortunately, this solution does not cover the case when the radar is over other menus,
		// thus allowing you to click through the overlapping area

		ImVec2 winpos = ImGui::GetWindowPos();

		if (State.RadarBorder) {
			const ImVec2 points[] = { {winpos.x + 3.f * State.dpiScale, winpos.y + 1.f * State.dpiScale}, {winpos.x - 5.f * State.dpiScale + ImGui::GetWindowWidth(), winpos.y + 1.f * State.dpiScale}, {winpos.x - 5.f * State.dpiScale + ImGui::GetWindowWidth(), winpos.y + ImGui::GetWindowHeight() - 4.f * State.dpiScale}, {winpos.x + 3.f * State.dpiScale, winpos.y + ImGui::GetWindowHeight() - 4.f * State.dpiScale}, {winpos.x + 3.f * State.dpiScale, winpos.y + 1.f * State.dpiScale} };
			for (size_t i = 0; i < std::size(points); i++) {
				ImGui::GetCurrentWindow()->DrawList->AddLine(points[i], points[i + 1], State.RgbMenuTheme ? ImGui::GetColorU32(ImVec4(State.RgbColor.x, State.RgbColor.y, State.RgbColor.z, State.SelectedColor.w)) : ImGui::GetColorU32(State.SelectedColor), 2.f);
			}
		}

		ImVec4 RadarColor = ImVec4(1.f, 1.f, 1.f, 0.75f);
		if (State.RgbMenuTheme)
			RadarColor = { State.RgbColor.x, State.RgbColor.y, State.RgbColor.z, State.SelectedColor.w };
		else
			RadarColor = State.SelectedColor;

		GameOptions options;

		ImGui::Image((void*)map.mapImage.shaderResourceView,
			ImVec2((float)map.mapImage.imageWidth * 0.5F, (float)map.mapImage.imageHeight * 0.5F) * State.dpiScale,
			ImVec2((float)State.RadarExtraWidth * State.dpiScale, (float)State.RadarExtraHeight * State.dpiScale),
			(State.FlipSkeld && State.mapType == Settings::MapType::Ship) ? ImVec2(1.0f, 0.0f) : ImVec2(0.0f, 0.0f),
			(State.FlipSkeld && State.mapType == Settings::MapType::Ship) ? ImVec2(0.0f, 1.0f) : ImVec2(1.0f, 1.0f),
			RadarColor);

#ifdef __ANDROID__
		std::vector<RadarPlayerSnap> playersCopy;
		std::vector<RadarBodySnap> bodiesCopy;
		{
			std::lock_guard<std::mutex> lock(g_radarSnapMtx);
			playersCopy = g_radarPlayers;
			bodiesCopy = g_radarBodies;
		}
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		float xOffset = getMapXOffsetSkeld(map.x_offset) + (float)State.RadarExtraWidth;
		float yOffset = map.y_offset + (float)State.RadarExtraHeight;

		for (const auto& p : playersCopy) {
			if (!State.ShowRadar_Ghosts && p.isDead) continue;
			if (State.RadarDrawIcons && icons.count(ICON_TYPES::PLAYER) && icons.count(ICON_TYPES::PLAYERVISOR)) {
				const IconTexture& icon = icons.at(ICON_TYPES::PLAYER);
				const IconTexture& visor = icons.at(ICON_TYPES::PLAYERVISOR);
				float halfW = icon.iconImage.imageWidth * icon.scale * 0.5f;
				float halfH = icon.iconImage.imageHeight * icon.scale * 0.5f;
				float radX = xOffset + (p.pos.x - halfW) * map.scale;
				float radY = yOffset - (p.pos.y - halfH) * map.scale;
				float radXMax = xOffset + (p.pos.x + halfW) * map.scale;
				float radYMax = yOffset - (p.pos.y + halfH) * map.scale;
				ImVec2 pMin = ImVec2(radX, radYMax) * State.dpiScale + winpos;
				ImVec2 pMax = ImVec2(radXMax, radY) * State.dpiScale + winpos;
				drawList->AddImage((void*)icon.iconImage.shaderResourceView, pMin, pMax, ImVec2(0, 0), ImVec2(1, 1), p.color);
				drawList->AddImage((void*)visor.iconImage.shaderResourceView, pMin, pMax, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));
			} else {
				float radX = xOffset + (p.pos.x * map.scale);
				float radY = yOffset - (p.pos.y * map.scale);
				ImVec2 center = ImVec2(radX, radY) * State.dpiScale + winpos;
				if (p.isImpostorHighlight) {
					float r = 4.5f * State.dpiScale;
					drawList->AddRectFilled(ImVec2(center.x - r, center.y - r), ImVec2(center.x + r, center.y + r), p.color);
					drawList->AddRect(ImVec2(center.x - r, center.y - r), ImVec2(center.x + r, center.y + r), p.statusColor, 0.f, 0, 1.5f);
				} else {
					drawList->AddCircleFilled(center, 4.5f * State.dpiScale, p.color);
					drawList->AddCircle(center, 4.5f * State.dpiScale, p.statusColor, 0, 1.5f);
				}
			}
		}

		if (State.ShowRadar_DeadBodies) {
			for (const auto& b : bodiesCopy) {
				if (State.RadarDrawIcons && icons.count(ICON_TYPES::DEAD)) {
					const IconTexture& icon = icons.at(ICON_TYPES::DEAD);
					float halfW = icon.iconImage.imageWidth * icon.scale * 0.5f;
					float halfH = icon.iconImage.imageHeight * icon.scale * 0.5f;
					float radX = xOffset + (b.pos.x - halfW) * map.scale;
					float radY = yOffset - (b.pos.y - halfH) * map.scale;
					float radXMax = xOffset + (b.pos.x + halfW) * map.scale;
					float radYMax = yOffset - (b.pos.y + halfH) * map.scale;
					drawList->AddImage((void*)icon.iconImage.shaderResourceView,
						ImVec2(radX, radYMax) * State.dpiScale + winpos,
						ImVec2(radXMax, radY) * State.dpiScale + winpos,
						ImVec2(0, 0), ImVec2(1, 1), b.color);
				} else {
					float radX = xOffset + (b.pos.x * map.scale);
					float radY = yOffset - (b.pos.y * map.scale);
					drawList->AddText(ImGui::GetFont(), 16 * State.dpiScale,
						ImVec2(radX - 5.F, radY - 6.75F) * State.dpiScale + winpos, b.color, "X");
				}
			}
		}
#else
		for (auto player : GetAllPlayerControl()) {
			auto playerData = GetPlayerData(player);

			if (!playerData || (!State.ShowRadar_Ghosts && playerData->fields.IsDead))
				continue;

			if (State.RadarDrawIcons)
				drawPlayerIcon(player, winpos, GetRadarPlayerColor(playerData));
			else
				drawPlayerDot(player, winpos, GetRadarPlayerColor(playerData), GetRadarPlayerColorStatus(playerData));
		}

		if (State.ShowRadar_DeadBodies) {
			for (auto deadBody : GetAllDeadBodies()) {
				auto playerId = deadBody->fields.ParentId;
				auto playerData = GetPlayerDataById(playerId);

				if (std::find(State.validDeadBodyIds.begin(), State.validDeadBodyIds.end(), playerId) == State.validDeadBodyIds.end())
					continue; // the dead body has been fully dissolved or invalid in this case, don't render it

				if (State.RadarDrawIcons)
					drawDeadPlayerIcon(deadBody, winpos, GetRadarPlayerColor(playerData));
				else
					drawDeadPlayerDot(deadBody, winpos, GetRadarPlayerColor(playerData));
			}
		}
#endif

		OnClick();

		ImGui::End();

		ImGui::PopStyleVar(1);
#ifdef __ANDROID__
		State.dpiScale = origDpi;
#endif
	}

#ifdef __ANDROID__
	void UpdateSnapshot() {
		if (!IsInGame() || !State.ShowRadar || State.PanicMode) {
			std::lock_guard<std::mutex> lock(g_radarSnapMtx);
			g_radarPlayers.clear();
			g_radarBodies.clear();
			return;
		}
		std::vector<RadarPlayerSnap> players;
		std::vector<RadarBodySnap> bodies;
		auto* localData = (Game::pLocalPlayer && *Game::pLocalPlayer) ? GetPlayerData(*Game::pLocalPlayer) : nullptr;
		bool localIsImp = localData && PlayerIsImpostor(localData);

		for (auto* player : GetAllPlayerControl()) {
			if (!player) continue;
			auto* playerData = GetPlayerData(player);
			if (!playerData || playerData->fields.Disconnected) continue;
			RadarPlayerSnap snap{};
			snap.pos = app::PlayerControl_GetTruePosition(player, NULL);
			snap.color = GetRadarPlayerColor(playerData);
			snap.statusColor = GetRadarPlayerColorStatus(playerData);
			snap.isDead = playerData->fields.IsDead;
			snap.isImpostorHighlight = (State.RevealRoles || localIsImp) && PlayerIsImpostor(playerData);
			players.push_back(snap);
		}

		if (State.ShowRadar_DeadBodies) {
			for (auto* deadBody : GetAllDeadBodies()) {
				if (!deadBody) continue;
				auto playerId = deadBody->fields.ParentId;
				if (std::find(State.validDeadBodyIds.begin(), State.validDeadBodyIds.end(), playerId) == State.validDeadBodyIds.end())
					continue;
				auto* playerData = GetPlayerDataById(playerId);
				if (!playerData) continue;
				RadarBodySnap b{};
				b.pos = app::DeadBody_get_TruePosition(deadBody, NULL);
				b.color = GetRadarPlayerColor(playerData);
				bodies.push_back(b);
			}
		}

		std::lock_guard<std::mutex> lock(g_radarSnapMtx);
		g_radarPlayers = std::move(players);
		g_radarBodies = std::move(bodies);
	}
#endif
}