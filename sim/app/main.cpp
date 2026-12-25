/* Pocket80 simulator - entry point of the graphical application */

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

#include "app.h"
#include "config.h"
#include "fonts.h"

static void set_style(float scale)
{
	ImGui::StyleColorsDark();
	ImGuiStyle &style = ImGui::GetStyle();

	style.WindowRounding = 4;
	style.FrameRounding = 3;
	style.TabRounding = 3;
	style.GrabRounding = 3;
	style.WindowMenuButtonPosition = ImGuiDir_None;
	style.ScaleAllSizes(scale);
	style.FontScaleDpi = scale;

	auto set = [&style](ImGuiCol id, int r, int g, int b, int a = 255) {
		style.Colors[id] = ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
	};
	set(ImGuiCol_WindowBg, 30, 32, 35);
	set(ImGuiCol_ChildBg, 30, 32, 35, 0);
	set(ImGuiCol_PopupBg, 38, 40, 44);
	set(ImGuiCol_MenuBarBg, 38, 40, 44);
	set(ImGuiCol_Border, 62, 65, 70);
	set(ImGuiCol_FrameBg, 48, 51, 56);
	set(ImGuiCol_FrameBgHovered, 62, 66, 72);
	set(ImGuiCol_FrameBgActive, 72, 76, 83);
	set(ImGuiCol_TitleBg, 24, 26, 28);
	set(ImGuiCol_TitleBgActive, 24, 26, 28);
	set(ImGuiCol_Button, 58, 62, 68);
	set(ImGuiCol_ButtonHovered, 76, 81, 89);
	set(ImGuiCol_ButtonActive, 214, 106, 30);
	set(ImGuiCol_Header, 58, 62, 68);
	set(ImGuiCol_HeaderHovered, 76, 81, 89);
	set(ImGuiCol_HeaderActive, 90, 96, 105);
	set(ImGuiCol_CheckMark, 240, 130, 45);
	set(ImGuiCol_SliderGrab, 214, 106, 30);
	set(ImGuiCol_SliderGrabActive, 240, 130, 45);
	set(ImGuiCol_Tab, 38, 40, 44);
	set(ImGuiCol_TabHovered, 76, 81, 89);
	set(ImGuiCol_TabSelected, 58, 62, 68);
	set(ImGuiCol_TabSelectedOverline, 214, 106, 30);
	set(ImGuiCol_TabDimmed, 32, 34, 37);
	set(ImGuiCol_TabDimmedSelected, 48, 51, 56);
	set(ImGuiCol_TabDimmedSelectedOverline, 90, 96, 105);
	set(ImGuiCol_SeparatorHovered, 214, 106, 30);
	set(ImGuiCol_SeparatorActive, 240, 130, 45);
	set(ImGuiCol_ResizeGripHovered, 214, 106, 30);
	set(ImGuiCol_TextSelectedBg, 214, 106, 30, 110);
	set(ImGuiCol_DockingEmptyBg, 24, 26, 28);
}

int main(int argc, char *argv[])
{
	std::string rom;
	bool paused = false;

	for (int i = 1; i < argc; ++i) {
		if (strcmp(argv[i], "--paused") == 0) {
			paused = true;
		}
		else if (argv[i][0] == '-' || !rom.empty()) {
			printf("Usage: pocket80-sim [--paused] [ROM]\n"
				"Simulator of the Pocket80 computer. ROM is a .bin, .hex or .ihx file.\n");
			return strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0 ? 0 : 1;
		}
		else {
			rom = argv[i];
		}
	}

	SDL_SetAppMetadata("Pocket80 simulator", "1.0", "pocket80-sim");
	if (!SDL_Init(SDL_INIT_VIDEO)) {
		fprintf(stderr, "SDL: %s\n", SDL_GetError());
		return 1;
	}

	float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
	if (scale <= 0) {
		scale = 1;
	}
	int width = static_cast<int>(1560 * scale), height = static_cast<int>(960 * scale);
	SDL_Rect usable;
	if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable)) {
		width = std::min(width, usable.w);
		height = std::min(height, usable.h);
	}

	SDL_Window *window = SDL_CreateWindow("Pocket80", width, height,
		SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
	SDL_Renderer *renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
	if (!renderer) {
		fprintf(stderr, "SDL: %s\n", SDL_GetError());
		return 1;
	}
	bool vsync = SDL_SetRenderVSync(renderer, 1);

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	std::string ini = Config::dir() + "layout.ini";
	io.IniFilename = ini.c_str();
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	io.ConfigWindowsMoveFromTitleBarOnly = true;
	set_style(scale);
	(void)io.Fonts->AddFontFromMemoryCompressedTTF(font_ui_compressed_data, font_ui_compressed_size, 15.0f);
	ImFont *mono = io.Fonts->AddFontFromMemoryCompressedTTF(font_mono_compressed_data, font_mono_compressed_size, 14.0f);

	ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
	ImGui_ImplSDLRenderer3_Init(renderer);

	{
		App app(window, mono);
		if (!rom.empty() && app.load(rom) && paused) {
			app.set_running(false);
		}

		uint64_t last = SDL_GetTicksNS();
		for (bool run = true; run;) {
			SDL_Event event;
			while (SDL_PollEvent(&event)) {
				ImGui_ImplSDL3_ProcessEvent(&event);
				run = app.event(event) && run;
			}

			uint64_t now = SDL_GetTicksNS();
			double dt = (now - last) / 1e9;
			last = now;

			ImGui_ImplSDLRenderer3_NewFrame();
			ImGui_ImplSDL3_NewFrame();
			ImGui::NewFrame();
			app.frame(dt);
			ImGui::Render();

			SDL_SetRenderScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
			SDL_SetRenderDrawColor(renderer, 24, 26, 28, 255);
			SDL_RenderClear(renderer);
			ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
			SDL_RenderPresent(renderer);

			/* No vsync, or the window is hidden: keep the simulation going at ~60 Hz */
			uint64_t spent = SDL_GetTicksNS() - now;
			if ((!vsync || (SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED))) && spent < 16000000) {
				SDL_DelayNS(16000000 - spent);
			}
		}
	}

	ImGui_ImplSDLRenderer3_Shutdown();
	ImGui_ImplSDL3_Shutdown();
	ImGui::DestroyContext();
	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);
	SDL_Quit();

	return 0;
}
