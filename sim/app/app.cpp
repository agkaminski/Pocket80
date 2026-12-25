/* Pocket80 simulator - graphical application: main loop, menu and files */

#include "app.h"

#include <algorithm>
#include <cmath>

#include "imgui_internal.h"
#include "imgui_stdlib.h"
#include "imgui_memory_editor.h"

static constexpr int kSampleRate = 48000;

static const char *const window_names[] = {
	"Pocket80", "CPU", "Disassembly", "Memory", "Breakpoints", "Peripherals", "Expansion & power",
	"USB UART", "Expansion UART", "Log",
};

App::App(SDL_Window *window, ImFont *mono) : window_(window), mono_(mono), mem_edit_(new MemoryEditor)
{
	config_.load();
	apply_config();

	std::vector<uint8_t> data;
	if (read_file(config_.eeprom_file(), data)) {
		std::copy_n(data.begin(), std::min(data.size(), board_.eeprom.data.size()), board_.eeprom.data.begin());
	}

	if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
		SDL_AudioSpec spec = { SDL_AUDIO_F32, 1, kSampleRate };
		audio_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
		if (audio_) {
			SDL_ResumeAudioStreamDevice(audio_);
		}
	}
	if (!audio_) {
		board_.log("No sound: %s", SDL_GetError());
	}

	message("Open a ROM image or drop it on the window");
}

App::~App()
{
	save_eeprom();
	(void)config_.save();
	SDL_DestroyAudioStream(audio_);
	delete mem_edit_;
}

void App::message(const std::string &text, bool error)
{
	status_ = text;
	status_error_ = error;
	if (error) {
		board_.log("%s", text.c_str());
	}
}

std::string App::symbol_or_hex(uint16_t addr) const
{
	char hex[8];
	snprintf(hex, sizeof(hex), "%04X", addr);
	std::string sym = symbols_.nearest(addr);
	return sym.empty() ? hex : std::string(hex) + " " + sym;
}

/* Settings that can be changed at any time */
void App::apply_config()
{
	static const char *const links[] = { "/tmp/pocket80-usb", "/tmp/pocket80-exp" };

	board_.keyboard.bounce_ticks = static_cast<uint64_t>(config_.bounce_ms) * Board::kClock / 1000;
	board_.skip_reset_delay = !config_.reset_delay;
	board_.ram_init = static_cast<Board::RamInit>(config_.ram_init);
	board_.ram_fill = config_.ram_fill;

	for (int i = 0; i < 2; ++i) {
		std::string error;
		if (config_.pty[i] && !pty_[i].is_open()) {
			if (!pty_[i].open(links[i], error)) {
				config_.pty[i] = false;
				message(error, true);
			}
		}
		else if (!config_.pty[i]) {
			pty_[i].close();
		}
	}
}

/* ---- ROM and other files ---- */

void App::power_cycle()
{
	board_.set_power(false);
	board_.seed = static_cast<uint32_t>(SDL_GetTicksNS());
	board_.set_power(true);
	ticks_due_ = 0;
}

bool App::load(const std::string &path)
{
	std::vector<uint8_t> image;
	std::string error;

	if (!load_rom(path, image, error)) {
		message(error, true);
		return false;
	}

	/* Before reading, a newer file will be picked up by check_rom_file() */
	rom_info_ = {};
	(void)SDL_GetPathInfo(path.c_str(), &rom_info_);
	rom_pending_ = rom_info_;

	std::copy(image.begin(), image.end(), board_.rom.data.begin());
	board_.rom.modified = false;
	board_.rom.protect = config_.rom_protect;

	bool reload = path == rom_path_;
	rom_path_ = path;
	symbols_path_ = symbols_.load_for_rom(path);
	config_.add_recent(path);
	(void)config_.save();

	std::string name = path.substr(path.find_last_of('/') + 1);
	SDL_SetWindowTitle(window_, ("Pocket80 - " + name).c_str());

	power_cycle();
	if (!reload) {
		running_ = config_.run_on_load;
	}
	message((reload ? "Reloaded " : "Loaded ") + name +
		(symbols_path_.empty() ? ", no symbols" : ", " + std::to_string(symbols_.all().size()) + " symbols"));
	return true;
}

static bool same_file(const SDL_PathInfo &a, const SDL_PathInfo &b)
{
	return a.modify_time == b.modify_time && a.size == b.size;
}

void App::check_rom_file()
{
	double now = SDL_GetTicks() / 1000.0;

	if (rom_path_.empty() || !config_.auto_reload || now - rom_check_ < 0.3) {
		return;
	}
	rom_check_ = now;

	/* The file is loaded once it stops changing */
	SDL_PathInfo info;
	if (!SDL_GetPathInfo(rom_path_.c_str(), &info) || info.size == 0) {
		return;
	}
	if (!same_file(info, rom_info_) && same_file(info, rom_pending_)) {
		if (!load(rom_path_)) {
			rom_info_ = info; /* do not repeat the error */
		}
	}
	rom_pending_ = info;
}

void App::save_eeprom()
{
	if (!board_.eeprom.modified) {
		return;
	}
	board_.eeprom.modified = false;
	if (!write_file(config_.eeprom_file(), board_.eeprom.data.data(), board_.eeprom.data.size())) {
		message("Cannot write " + config_.eeprom_file(), true);
	}
}

void App::dialog_callback(void *arg, const char *const *files, int)
{
	/* May be called from another thread. An empty path asks for a manual entry */
	DialogArg *dialog = static_cast<DialogArg *>(arg);
	if (!files || files[0]) {
		std::lock_guard<std::mutex> lock(dialog->app->dialog_mutex_);
		dialog->app->dialog_results_.emplace_back(dialog->kind, files ? files[0] : "");
	}
	delete dialog;
}

void App::open_dialog(Dialog kind)
{
	static const SDL_DialogFileFilter rom_filter[] = { { "ROM images", "bin;hex;ihx" }, { "All files", "*" } };
	static const SDL_DialogFileFilter bin_filter[] = { { "Binary files", "bin" }, { "All files", "*" } };
	DialogArg *arg = new DialogArg { this, kind };

	switch (kind) {
	case Dialog::kRom: {
		std::string dir = rom_path_.empty() ? "" : rom_path_.substr(0, rom_path_.find_last_of('/') + 1);
		SDL_ShowOpenFileDialog(dialog_callback, arg, window_, rom_filter, 2, dir.empty() ? nullptr : dir.c_str(), false);
		break;
	}
	case Dialog::kLoadEeprom:
	case Dialog::kUartFile:
		SDL_ShowOpenFileDialog(dialog_callback, arg, window_, nullptr, 0, nullptr, false);
		break;
	default:
		SDL_ShowSaveFileDialog(dialog_callback, arg, window_, bin_filter, 2, nullptr);
		break;
	}
}

void App::dialog_done(Dialog kind, const std::string &path)
{
	std::vector<uint8_t> data;

	auto save = [&](const uint8_t *src, size_t len) {
		bool ok = write_file(path, src, len);
		message(ok ? "Saved " + path : "Cannot write " + path, !ok);
	};

	switch (kind) {
	case Dialog::kRom:
		(void)load(path);
		break;
	case Dialog::kSaveAll:
		data = board_.dump();
		save(data.data(), data.size());
		break;
	case Dialog::kSaveRom:
		save(board_.rom.data.data(), board_.rom.data.size());
		break;
	case Dialog::kSaveRam:
		save(board_.ram.data(), board_.ram.size());
		break;
	case Dialog::kSaveEeprom:
		save(board_.eeprom.data.data(), board_.eeprom.data.size());
		break;
	case Dialog::kLoadEeprom:
		if (!read_file(path, data) || data.size() > board_.eeprom.data.size()) {
			message("Cannot load " + path + " to the I2C EEPROM", true);
			break;
		}
		board_.eeprom.data.fill(0xff);
		std::copy(data.begin(), data.end(), board_.eeprom.data.begin());
		board_.eeprom.modified = true;
		message("I2C EEPROM loaded from " + path);
		break;
	case Dialog::kUartFile:
		if (!read_file(path, data)) {
			message("Cannot read " + path, true);
			break;
		}
		board_.uart[uart_file_].tx.insert(board_.uart[uart_file_].tx.end(), data.begin(), data.end());
		message("Sending " + path);
		break;
	}
}

/* ---- Input ---- */

void App::action(Action action)
{
	bool idle = !running_ && board_.power();

	switch (action) {
	case Action::kRun:
		set_running(!running_);
		break;
	case Action::kStepInto:
		if (idle) {
			board_.step_into();
			running_ = true;
		}
		break;
	case Action::kStepOver:
		if (idle) {
			board_.step_over();
			running_ = true;
		}
		break;
	case Action::kStepOut:
		if (idle) {
			board_.step_out();
			running_ = true;
		}
		break;
	case Action::kReset:
		board_.set_reset_button(true);
		board_.set_reset_button(false);
		break;
	case Action::kPowerCycle:
		power_cycle();
		break;
	case Action::kMute:
		config_.mute = !config_.mute;
		break;
	case Action::kReload:
		if (!rom_path_.empty()) {
			(void)load(rom_path_);
		}
		break;
	default:
		break;
	}
}

void App::set_running(bool run)
{
	if (!run && running_ && board_.power() && !board_.in_reset()) {
		/* Finish the current instruction, registers are consistent only then */
		board_.step_into();
		(void)board_.run(1000);
		dis_follow_ = true;
	}
	board_.cancel_step();
	running_ = run;
	ticks_due_ = 0;
	if (audio_) {
		SDL_ClearAudioStream(audio_);
	}
}

bool App::event(const SDL_Event &event)
{
	switch (event.type) {
	case SDL_EVENT_QUIT:
		return false;

	case SDL_EVENT_DROP_FILE:
		(void)load(event.drop.data);
		break;

	case SDL_EVENT_WINDOW_FOCUS_LOST:
		keys_host_ = 0;
		break;

	case SDL_EVENT_KEY_UP:
		for (int i = 0; i < Keyboard::kKeys; ++i) {
			if (config_.keys[i].matches(event.key.key)) {
				keys_host_ &= ~(1u << i);
			}
		}
		break;

	case SDL_EVENT_KEY_DOWN: {
		SDL_Keycode key = event.key.key;

		if (capture_) {
			if (!event.key.repeat) {
				*capture_ = (key == SDLK_ESCAPE) ? SDLK_UNKNOWN : key;
				capture_ = nullptr;
				(void)config_.save();
			}
			break;
		}
		if (ImGui::GetIO().WantTextInput) {
			break;
		}
		for (int i = 0; i < 2; ++i) {
			if (terminal_[i].focused() && terminal_[i].key(event.key, board_.uart[i].tx)) {
				return true;
			}
		}
		/* Leave the shortcuts with modifiers for the menu and the terminal */
		if (event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) {
			break;
		}
		if (!event.key.repeat) {
			for (int i = 0; i < Keyboard::kKeys; ++i) {
				if (config_.keys[i].matches(key)) {
					keys_host_ |= 1u << i;
					keys_pending_ |= 1u << i;
				}
			}
		}
		for (size_t i = 0; i < config_.actions.size(); ++i) {
			bool step = i >= static_cast<size_t>(Action::kStepInto) && i <= static_cast<size_t>(Action::kStepOut);
			if (config_.actions[i].matches(key) && (!event.key.repeat || step)) {
				action(static_cast<Action>(i));
			}
		}
		break;
	}

	default:
		break;
	}

	return true;
}

void App::update_keys()
{
	uint32_t want = keys_host_ | keys_latched_ | keys_pending_;
	if (key_mouse_ >= 0) {
		want |= 1u << key_mouse_;
	}
	keys_pending_ = 0;

	for (int i = 0; i < Keyboard::kKeys; ++i) {
		bool pressed = board_.keyboard.pressed(i);
		if (want & (1u << i)) {
			if (!pressed) {
				board_.keyboard.set(i, true, board_.now());
				/* A short click must be visible to the firmware */
				key_until_[i] = board_.now() + Board::kClock / 25;
			}
		}
		else if (pressed && board_.now() >= key_until_[i]) {
			board_.keyboard.set(i, false, board_.now());
		}
	}
}

/* ---- Simulation ---- */

void App::simulate(double dt)
{
	dt = std::min(dt, 0.1);
	leds_ = running_ || board_.stepping() ? leds_ : board_.take_leds();

	if (running_) {
		bool sound = audio_ && speed_ > 0 && !config_.mute;
		board_.audio_step = sound ? Board::kClock * speed_ / kSampleRate : 0;

		bool stopped = false;
		if (speed_ > 0) {
			ticks_due_ += dt * Board::kClock * speed_;
			uint64_t ticks = static_cast<uint64_t>(ticks_due_);
			uint64_t limit = SDL_GetTicksNS() + 40000000;
			while (ticks > 0 && !stopped) {
				uint64_t done = board_.run(std::min<uint64_t>(ticks, 50000));
				ticks -= done;
				ticks_due_ -= done;
				stopped = board_.stop_reason() != Board::Stop::kNone;
				if (SDL_GetTicksNS() > limit) {
					/* The host is too slow, do not accumulate the delay */
					ticks_due_ = 0;
					break;
				}
			}
		}
		else {
			uint64_t limit = SDL_GetTicksNS() + 12000000;
			do {
				(void)board_.run(20000);
				stopped = board_.stop_reason() != Board::Stop::kNone;
			} while (!stopped && SDL_GetTicksNS() < limit);
		}

		if (stopped) {
			running_ = false;
			ticks_due_ = 0;
			dis_follow_ = true;

			std::string pc = " at " + symbol_or_hex(board_.pc());
			char text[64];
			switch (board_.stop_reason()) {
			case Board::Stop::kBreakpoint:
				message("Breakpoint" + pc);
				break;
			case Board::Stop::kWatchpoint:
				snprintf(text, sizeof(text), "Watchpoint %04X", board_.stop_address());
				message(text + (", instruction" + pc));
				break;
			case Board::Stop::kIoBreakpoint:
				snprintf(text, sizeof(text), "I/O breakpoint, port %02X", board_.stop_address());
				message(text + (", instruction" + pc));
				break;
			default:
				message("Paused" + pc);
				break;
			}
			/* Watchpoints hit in the middle of an instruction */
			if (board_.stop_reason() == Board::Stop::kWatchpoint || board_.stop_reason() == Board::Stop::kIoBreakpoint) {
				board_.step_into();
				(void)board_.run(1000);
			}
		}
		leds_ = board_.take_leds();

		if (audio_ && !board_.audio.empty()) {
			int queued = SDL_GetAudioStreamQueued(audio_) / static_cast<int>(sizeof(float));
			if (queued == 0) {
				/* Headroom for uneven frames */
				std::vector<float> silence(kSampleRate / 30);
				SDL_PutAudioStreamData(audio_, silence.data(), silence.size() * sizeof(float));
			}
			if (queued < kSampleRate / 6) {
				SDL_SetAudioStreamGain(audio_, config_.volume);
				SDL_PutAudioStreamData(audio_, board_.audio.data(), board_.audio.size() * sizeof(float));
			}
		}
	}
	board_.audio.clear();

	/* Measured speed */
	speed_time_ += dt;
	if (speed_time_ >= 0.5) {
		real_speed_ = (board_.now() - speed_ticks_) / speed_time_ / Board::kClock;
		speed_ticks_ = board_.now();
		speed_time_ = 0;
	}
}

void App::update_uarts()
{
	for (int i = 0; i < 2; ++i) {
		std::deque<uint8_t> &rx = board_.uart[i].rx;
		if (!rx.empty()) {
			std::vector<uint8_t> data(rx.begin(), rx.end());
			rx.clear();
			for (uint8_t c : data) {
				terminal_[i].put(c);
			}
			pty_[i].write(data.data(), data.size());
		}
		pty_[i].read(board_.uart[i].tx);
	}
}

/* ---- Main window ---- */

void App::menu()
{
	if (!ImGui::BeginMainMenuBar()) {
		return;
	}

	if (ImGui::BeginMenu("File")) {
		if (ImGui::MenuItem("Open ROM...", "Ctrl+O")) {
			open_dialog(Dialog::kRom);
		}
		if (ImGui::MenuItem("Open by path...")) {
			ask_path_ = true;
			ask_kind_ = Dialog::kRom;
			ask_text_ = rom_path_;
		}
		if (ImGui::BeginMenu("Recent", !config_.recent.empty())) {
			std::string chosen;
			for (const std::string &path : config_.recent) {
				if (ImGui::MenuItem(path.c_str())) {
					chosen = path;
				}
			}
			ImGui::EndMenu();
			if (!chosen.empty()) {
				(void)load(chosen);
			}
		}
		if (ImGui::MenuItem("Reload ROM", SDL_GetKeyName(config_.actions[static_cast<int>(Action::kReload)].key[0]), false,
				!rom_path_.empty())) {
			action(Action::kReload);
		}
		if (ImGui::MenuItem("Reload when the file changes", nullptr, &config_.auto_reload)) {
			(void)config_.save();
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Save memory dump (64 KB)...", "Ctrl+S")) {
			open_dialog(Dialog::kSaveAll);
		}
		if (ImGui::MenuItem("Save ROM (32 KB)...")) {
			open_dialog(Dialog::kSaveRom);
		}
		if (ImGui::MenuItem("Save RAM (32 KB)...")) {
			open_dialog(Dialog::kSaveRam);
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Load I2C EEPROM...")) {
			open_dialog(Dialog::kLoadEeprom);
		}
		if (ImGui::MenuItem("Save I2C EEPROM (64 KB)...")) {
			open_dialog(Dialog::kSaveEeprom);
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Quit", "Ctrl+Q")) {
			SDL_Event quit = {};
			quit.type = SDL_EVENT_QUIT;
			SDL_PushEvent(&quit);
		}
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Machine")) {
		for (size_t i = 0; i < config_.actions.size(); ++i) {
			const char *key = SDL_GetKeyName(config_.actions[i].key[0]);
			if (ImGui::MenuItem(action_name(static_cast<Action>(i)), key)) {
				action(static_cast<Action>(i));
			}
		}
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("View")) {
		for (int i = 0; i < IM_ARRAYSIZE(window_names); ++i) {
			ImGui::MenuItem(window_names[i], nullptr, &show_[i]);
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Reset layout")) {
			std::fill(std::begin(show_), std::end(show_), true);
			layout_done_ = false;
			ImGui::DockBuilderRemoveNode(ImGui::GetID("dock"));
		}
		ImGui::EndMenu();
	}
	if (ImGui::MenuItem("Settings")) {
		settings_open_ = true;
	}
	ImGui::EndMainMenuBar();

	if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, ImGuiInputFlags_RouteGlobal)) {
		open_dialog(Dialog::kRom);
	}
	if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)) {
		open_dialog(Dialog::kSaveAll);
	}
	if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Q, ImGuiInputFlags_RouteGlobal)) {
		SDL_Event quit = {};
		quit.type = SDL_EVENT_QUIT;
		SDL_PushEvent(&quit);
	}
}

void App::toolbar()
{
	const ImGuiStyle &style = ImGui::GetStyle();
	float height = ImGui::GetFrameHeight() + style.WindowPadding.y * 2;
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings;

	if (ImGui::BeginViewportSideBar("toolbar", nullptr, ImGuiDir_Up, height, flags)) {
		bool power = board_.power();
		if (ImGui::Checkbox("Power", &power)) {
			board_.set_power(power);
			if (power && !running_) {
				set_running(true);
			}
		}
		ImGui::SameLine();
		ImGui::Button("Reset");
		bool held = ImGui::IsItemActive();
		if (held != reset_held_) {
			reset_held_ = held;
			board_.set_reset_button(held);
		}
		ImGui::SetItemTooltip("RESET line, pin 32 of the debug connector.\nThe board is held in reset as long as the button is pressed");

		ImGui::SameLine(0, style.ItemSpacing.x * 3);
		float w = ImGui::CalcTextSize("Pause").x + style.FramePadding.x * 4;
		if (ImGui::Button(running_ ? "Pause" : "Run", ImVec2(w, 0))) {
			action(Action::kRun);
		}
		ImGui::BeginDisabled(running_ || !board_.power());
		const std::pair<const char *, Action> steps[] = {
			{ "Step into", Action::kStepInto }, { "Step over", Action::kStepOver }, { "Step out", Action::kStepOut },
		};
		for (auto &s : steps) {
			ImGui::SameLine();
			if (ImGui::Button(s.first)) {
				action(s.second);
			}
		}
		ImGui::EndDisabled();

		static const double speeds[] = { 0.1, 0.25, 0.5, 1, 2, 5, 0 };
		static const char *const speed_names[] = { "0.1x", "0.25x", "0.5x", "1x", "2x", "5x", "Max" };
		int current = 3;
		for (int i = 0; i < IM_ARRAYSIZE(speeds); ++i) {
			if (speeds[i] == speed_) {
				current = i;
			}
		}
		ImGui::SameLine(0, style.ItemSpacing.x * 3);
		ImGui::SetNextItemWidth(ImGui::CalcTextSize("0.25x").x + ImGui::GetFrameHeight() * 1.8f);
		if (ImGui::Combo("Speed", &current, speed_names, IM_ARRAYSIZE(speed_names))) {
			speed_ = speeds[current];
			ticks_due_ = 0;
		}

		ImGui::SameLine(0, style.ItemSpacing.x * 3);
		ImGui::Checkbox("Mute", &config_.mute);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
		int volume = static_cast<int>(config_.volume * 100 + 0.5f);
		if (ImGui::SliderInt("##volume", &volume, 0, 100, "%d%%")) {
			config_.volume = volume / 100.0f;
		}

		ImGui::SameLine(0, style.ItemSpacing.x * 3);
		if (!running_) {
			ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.25f, 1), "Paused");
		}
		else {
			ImGui::Text("%.2f MHz", real_speed_ * Board::kClock / 1e6);
		}
		ImGui::SameLine(0, style.ItemSpacing.x * 3);
		ImGui::TextColored(status_error_ ? ImVec4(1, 0.45f, 0.4f, 1) : ImVec4(0.65f, 0.67f, 0.7f, 1), "%s", status_.c_str());
	}
	ImGui::End();
}

void App::layout(unsigned dock)
{
	if (layout_done_) {
		return;
	}
	layout_done_ = true;

	/* Keep the layout saved by the user */
	ImGuiDockNode *node = ImGui::DockBuilderGetNode(dock);
	if (node && node->IsSplitNode()) {
		return;
	}

	ImGui::DockBuilderRemoveNode(dock);
	ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodeSize(dock, ImGui::GetMainViewport()->WorkSize);

	ImGuiID left, rest, right, center, top, bottom, right_top, right_bottom;
	ImGui::DockBuilderSplitNode(dock, ImGuiDir_Left, 0.36f, &left, &rest);
	ImGui::DockBuilderSplitNode(rest, ImGuiDir_Right, 0.42f, &right, &center);
	ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.42f, &bottom, &top);
	ImGui::DockBuilderSplitNode(right, ImGuiDir_Up, 0.34f, &right_top, &right_bottom);

	const std::pair<int, ImGuiID> place[] = {
		{ 0, left }, { 1, right_top }, { 4, right_top }, { 2, top }, { 3, bottom }, { 7, bottom }, { 8, bottom },
		{ 9, bottom }, { 5, right_bottom }, { 6, right_bottom },
	};
	for (auto &p : place) {
		ImGui::DockBuilderDockWindow(window_names[p.first], p.second);
	}
	ImGui::DockBuilderFinish(dock);

	/* Tabs visible at first */
	focus_[1] = 2;
	focus_[3] = 4;
	focus_[5] = 6;
}

void App::frame(double dt)
{
	check_rom_file();

	for (;;) {
		std::pair<Dialog, std::string> result;
		{
			std::lock_guard<std::mutex> lock(dialog_mutex_);
			if (dialog_results_.empty()) {
				break;
			}
			result = dialog_results_.front();
			dialog_results_.pop_front();
		}
		if (result.second.empty()) {
			/* No portal and no zenity */
			ask_path_ = true;
			ask_kind_ = result.first;
			ask_text_.clear();
		}
		else {
			dialog_done(result.first, result.second);
		}
	}

	update_keys();
	simulate(dt);
	update_uarts();

	double now = SDL_GetTicks() / 1000.0;
	if (now - save_check_ > 2) {
		save_check_ = now;
		save_eeprom();
	}

	menu();
	toolbar();
	ImGuiID dock = ImGui::GetID("dock");
	layout(dock);
	ImGui::DockSpaceOverViewport(dock, ImGui::GetMainViewport());

	/* Text area not drawn this frame can not own the keyboard */
	terminal_[0].lose_focus();
	terminal_[1].lose_focus();

	void (App::*const windows[])() = {
		&App::device_window, &App::cpu_window, &App::disassembly_window, &App::memory_window,
		&App::breakpoints_window, &App::peripherals_window, &App::expansion_window, nullptr, nullptr, &App::log_window,
	};
	for (int i = 0; i < IM_ARRAYSIZE(windows); ++i) {
		if (!show_[i]) {
			continue;
		}
		if (focus_[i] > 0 && --focus_[i] == 0) {
			ImGui::SetNextWindowFocus();
		}
		if (ImGui::Begin(window_names[i], &show_[i])) {
			if (windows[i]) {
				(this->*windows[i])();
			}
			else {
				uart_window(i - 7);
			}
		}
		else if (i == 0) {
			key_mouse_ = -1;
		}
		ImGui::End();
	}
	settings_window();

	if (ask_path_) {
		ImGui::OpenPopup("File path");
		ask_path_ = false;
	}
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 40, 0));
	if (ImGui::BeginPopupModal("File path", nullptr, ImGuiWindowFlags_NoResize)) {
		if (ImGui::IsWindowAppearing()) {
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth(-1);
		bool ok = ImGui::InputText("##path", &ask_text_, ImGuiInputTextFlags_EnterReturnsTrue);
		ok = ImGui::Button("OK") || ok;
		ImGui::SameLine();
		bool cancel = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
		if (ok && !ask_text_.empty()) {
			dialog_done(ask_kind_, ask_text_);
		}
		if ((ok && !ask_text_.empty()) || cancel) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}
