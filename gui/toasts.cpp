#include "pch-il2cpp.h"
#include "toasts.hpp"
#include "imgui/imgui.h"
#include "gui-helpers.hpp"
#include "state.hpp"
#include "DirectX.h"
#include "logger.h"

namespace Toasts
{
	std::vector<ToastInfo> pendingToasts = {};

	void AddToast(const std::string& header, const std::string& body, ImVec4 headerColor) {
		ToastInfo newToast;

		headerColor.w *= State.MenuThemeColor.w;
		newToast.headerColor = headerColor;
		newToast.header = header;
		newToast.body = body;
		newToast.maxTime = State.ToastMaxDuration;
		newToast.remainingTime = State.ToastMaxDuration;

		pendingToasts.push_back(newToast);
	}

	void Render() {
#ifdef __ANDROID__
		float edgePadding = 8.f * State.dpiScale;
		float topSafeMargin = 28.f * State.dpiScale;
		float toastWidth = 250.f * State.dpiScale;
		float toastHeight = 64.f * State.dpiScale;
		// Keep only the latest toast on Android so notifications never pile up
		if (pendingToasts.size() > 1) {
			pendingToasts.erase(pendingToasts.begin(), pendingToasts.end() - 1);
		}
#else
		float edgePadding = 15.f * State.dpiScale;
		float topSafeMargin = edgePadding;
		float toastWidth = 300.f * State.dpiScale;
		float toastHeight = 100.f * State.dpiScale;
#endif
		bool showToast = true; // just for p_open

		auto start = pendingToasts.size() > static_cast<std::size_t>(State.MaxToasts) ?
			pendingToasts.end() - State.MaxToasts : pendingToasts.begin();
		int offsetIndex = 0;
		float toastOffset = 0.f;

		float windowXOffset = (DirectX::GetWindowSize(true).x - DirectX::GetWindowSize(false).x) / 2.f;
		float windowYOffset = (DirectX::GetWindowSize(true).y - DirectX::GetWindowSize(false).y) / 2.f;

		for (auto it = start; it != pendingToasts.end();) {
			ToastInfo& toast = *it;
			bool clearToast = false;

#ifdef __ANDROID__
			float wrapWidth = toastWidth - 22.f * State.dpiScale;
			ImVec2 headerSz = ImGui::CalcTextSize(toast.header.c_str(), nullptr, false, wrapWidth);
			ImVec2 bodySz = ImGui::CalcTextSize(toast.body.c_str(), nullptr, false, wrapWidth);
			toastHeight = headerSz.y + bodySz.y + 34.f * State.dpiScale;
#else
			toastHeight = 50.f * State.dpiScale +
				ImGui::CalcTextSize(toast.body.c_str(), 0, false, toastWidth - 15.f * State.dpiScale).y;
#endif

			std::string windowName = std::format("###Toast_{}", offsetIndex);
			float toastXPos, toastYPos;

#ifdef __ANDROID__
			toastXPos = windowXOffset + (DirectX::GetWindowSize(false).x - toastWidth) / 2.f;
			toastYPos = windowYOffset + topSafeMargin + toastOffset;
#else
			switch ((AlignmentY)(std::clamp(State.ToastPositionX, 0, 2))) {
			case AlignmentY::Left:
				toastXPos = windowXOffset + edgePadding;
				break;
			case AlignmentY::Center:
				toastXPos = windowXOffset + (DirectX::GetWindowSize(false).x - toastWidth) / 2.f;
				break;
			case AlignmentY::Right:
				toastXPos = windowXOffset + DirectX::GetWindowSize(false).x - edgePadding - toastWidth;
				break;
			}

			toastYPos = State.ToastsOnTop ?
				windowYOffset + topSafeMargin + toastOffset :
				windowYOffset + DirectX::GetWindowSize(false).y - edgePadding - toastOffset - toastHeight;
#endif

#ifdef __ANDROID__
			ImGui::SetNextWindowSizeConstraints(ImVec2(toastWidth, 0.f), ImVec2(toastWidth, 240.f * State.dpiScale));
			ImGui::SetNextWindowPos(ImVec2(toastXPos, toastYPos), ImGuiCond_Always);
#else
			ImGui::SetNextWindowSize(ImVec2(toastWidth, toastHeight), ImGuiCond_Always);
			ImGui::SetNextWindowPos(ImVec2(toastXPos, toastYPos), ImGuiCond_Always);
#endif

			ImGui::PushStyleColor(ImGuiCol_Border, toast.headerColor);
			ImVec4 sliderColor = toast.headerColor;
			sliderColor.w *= State.MenuThemeColor.w * 0.8f; // apply transparency once again
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, sliderColor);
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, sliderColor);
			ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0.f, 0.f, 0.f, 0.f));

			ImGuiWindowFlags toastFlags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove;
#ifdef __ANDROID__
			toastFlags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize;
#endif
			ImGui::Begin(windowName.c_str(), &showToast, toastFlags);
			
			ImGui::TextColored(toast.headerColor, "%s", toast.header.c_str());
#ifdef __ANDROID__
			{
				float frac = (toast.maxTime > 0.001f) ? std::clamp(toast.remainingTime / toast.maxTime, 0.f, 1.f) : 0.f;
				ImVec2 pMin = ImGui::GetCursorScreenPos();
				float barW = ImGui::GetContentRegionAvail().x;
				float barH = 3.f * State.dpiScale;
				ImDrawList* dl = ImGui::GetWindowDrawList();
				dl->AddRectFilled(pMin, ImVec2(pMin.x + barW, pMin.y + barH), IM_COL32(60, 60, 70, 180), barH * 0.5f);
				dl->AddRectFilled(pMin, ImVec2(pMin.x + barW * frac, pMin.y + barH), ImGui::ColorConvertFloat4ToU32(toast.headerColor), barH * 0.5f);
				ImGui::Dummy(ImVec2(barW, barH + 2.f * State.dpiScale));
			}
			ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + ImGui::GetContentRegionAvail().x);
			ImGui::TextUnformatted(toast.body.c_str());
			ImGui::PopTextWrapPos();
#else
			ImGui::SameLine(toastWidth - 21.f * State.dpiScale);
			if (ImGui::Button(("\u00D7" + windowName).c_str())) clearToast = true;
			// AnimatedButton isn't used since it glows the close button when there's a new toast

			float remainingTimeVisual = toast.remainingTime; // so that the actual remainingTime cannot be modified
			ImGui::SetNextItemWidth(toastWidth - 15.f * State.dpiScale); // the slider starts from around 15 pixels

			ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
			SteppedSliderFloat("", &remainingTimeVisual, 0.f, toast.maxTime, 0.1f, "", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_NoInput);
			ImGui::PopItemFlag();

			ImGui::BeginChild(("child" + windowName).c_str(), ImVec2(toastWidth - 15.f * State.dpiScale, 0.f), false, ImGuiWindowFlags_NoBackground);

			ImGui::TextWrapped(toast.body.c_str());

			ImGui::EndChild();
#endif

			ImGui::End();
			ImGui::PopStyleColor(4);

			toast.remainingTime -= Time_get_deltaTime(NULL);
			if (toast.remainingTime <= 0.f || clearToast) {
				it = pendingToasts.erase(it);
			}
			else {
				++it;
				++offsetIndex;
				toastOffset += toastHeight + edgePadding;
			}
		}
	}
}