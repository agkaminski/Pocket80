/* Pocket80 simulator - peripherals, connectors, serial ports, log and settings */

#include "app.h"

#include <algorithm>

#include "imgui_stdlib.h"

static const ImVec4 kDim(0.55f, 0.57f, 0.6f, 1);
static const ImVec4 kAccent(0.95f, 0.55f, 0.2f, 1);

static bool begin_info(const char *id)
{
	if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingFixedFit)) {
		return false;
	}
	ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 7.5f);
	ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
	return true;
}

static void info(const char *name, const char *fmt, ...) IM_FMTARGS(2);
static void info(const char *name, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	ImGui::TableNextColumn();
	ImGui::TextColored(kDim, "%s", name);
	ImGui::TableNextColumn();
	ImGui::TextV(fmt, ap);
	va_end(ap);
}

static std::string bits(uint8_t val, uint8_t mask = 0xff)
{
	std::string out;
	for (int i = 7; i >= 0; --i) {
		out += (mask >> i) & 1 ? ((val >> i) & 1 ? '1' : '0') : '-';
	}
	return out;
}

static const char *service(uint8_t mask, int source)
{
	return (mask >> source) & 1 ? "  in service" : "";
}

void App::peripherals_window()
{
	ImGui::PushFont(mono_, 0);

	if (ImGui::CollapsingHeader("CTC  00-1F", ImGuiTreeNodeFlags_DefaultOpen)) {
		static const char *const roles[] = { "TO0, expansion", "UART clock", "speaker", "timer only" };
		for (int i = 0; i < 4; ++i) {
			const Ctc::Channel &c = board_.ctc.channel(i);
			const char *state = c.running ? "running" : c.wait_trigger ? "waits for a trigger" : "stopped";
			ImGui::Text("%d", i);
			ImGui::SameLine();
			ImGui::TextColored(kDim, "%s", roles[i]);
			ImGui::Text("  %s, %s /%u, constant %u, counter %02X", state, (c.control & Ctc::kCounter) ? "counter" : "timer",
				c.prescale(), c.constant, board_.ctc.read(i));
			uint32_t period = board_.ctc.period(i);
			if (period) {
				ImGui::Text("  %.2f Hz%s%s%s", static_cast<double>(Board::kClock) / period,
					(c.control & Ctc::kIrqEnable) ? ", IRQ on" : "", c.irq ? ", pending" : "",
					service(board_.ctc.in_service_mask(), i));
			}
		}
		ImGui::Text("Vector %02X   Speaker %.1f Hz   UART %.0f baud", board_.ctc.vector(), board_.tone(), board_.baud());
	}

	if (ImGui::CollapsingHeader("SIO  20-3F", ImGuiTreeNodeFlags_DefaultOpen)) {
		for (int i = 0; i < 2; ++i) {
			const Sio::Channel &c = board_.sio.channel(i);
			Sio::Format rx = board_.sio.rx_format(i), tx = board_.sio.tx_format(i);
			ImGui::Text("Channel %c", 'A' + i);
			ImGui::SameLine();
			ImGui::TextColored(kDim, "%s", i ? "expansion" : "USB");
			if (begin_info(i ? "siob" : "sioa")) {
				std::string wr;
				for (uint8_t r : c.wr) {
					char text[4];
					snprintf(text, sizeof(text), "%02X ", r);
					wr += text;
				}
				info("WR0-7", "%s pointer %d", wr.c_str(), c.pointer);
				info("RR0 RR1", "%s %s", bits(board_.sio.rr0(i)).c_str(), bits(board_.sio.rr1(i)).c_str());
				const char *parity = !rx.parity ? "N" : rx.even ? "E" : "O";
				if (board_.sio.async(i)) {
					info("Format", "rx %d tx %d bits, parity %s, stop %.1f, x%d", rx.bits, tx.bits, parity,
						rx.stop_halves / 2.0, rx.clock_div);
				}
				info("Receiver", "%s, %d in FIFO", (c.wr[3] & 1) ? "on" : "off", c.count);
				info("Transmitter", "%s, %s", (c.wr[5] & 8) ? "on" : "off", c.tx_full ? "buffer full" : c.tx_busy ? "sending" : "idle");
				ImGui::EndTable();
			}
		}
		ImGui::Text("RR2 %02X   In service %s", board_.sio.rr2(), bits(board_.sio.in_service_mask(), 0x3f).c_str());
		ImGui::Text("Overruns %u   Framing errors %u", board_.sio.overruns, board_.sio.framing_errors);
	}

	if (ImGui::CollapsingHeader("PIO  40-5F", ImGuiTreeNodeFlags_DefaultOpen)) {
		static const char *const modes[] = { "0 output", "1 input", "2 bidirectional", "3 bit control" };
		for (int i = 0; i < 2; ++i) {
			const Pio::Port &p = board_.pio.port(i);
			ImGui::Text("Port %c", 'A' + i);
			if (begin_info(i ? "piob" : "pioa")) {
				info("Mode", "%s", modes[p.mode]);
				info("Output", "%s", bits(p.output, board_.pio.driven(i)).c_str());
				info("Lines", "%s", bits(p.pins).c_str());
				info("Interrupts", "%s, vector %02X%s%s", (p.irq_control & 0x80) ? "on" : "off", p.vector,
					p.irq ? ", pending" : "", service(board_.pio.in_service_mask(), i));
				if (p.mode == Pio::kBitControl) {
					info("Monitored", "%s %s, active %s", bits(~p.mask).c_str(), (p.irq_control & 0x40) ? "AND" : "OR",
						(p.irq_control & 0x20) ? "high" : "low");
				}
				ImGui::EndTable();
			}
		}
	}

	if (ImGui::CollapsingHeader("Memories")) {
		if (begin_info("mem")) {
			info("ROM", "%s, protection %s%s", board_.rom.busy(board_.now()) ? "write cycle" : "ready",
				board_.rom.protect ? "on" : "off", board_.rom.modified ? ", modified" : "");
			info("I2C EEPROM", "%s, address %04X", board_.eeprom.busy(board_.now()) ? "write cycle" : "ready",
				board_.eeprom.address());
			info("I2C bytes", "%u read, %u written", board_.eeprom.reads, board_.eeprom.writes);
			ImGui::EndTable();
		}
	}
	ImGui::PopFont();
}

void App::expansion_window()
{
	ImGui::SeparatorText("Expansion connector J2");
	ImGui::TextColored(kDim, "Level forced from the outside. Z - not connected, reads as 1");

	if (ImGui::BeginTable("pins", 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
		ImGui::TableSetupColumn("Line");
		ImGui::TableSetupColumn("Direction");
		ImGui::TableSetupColumn("Level");
		ImGui::TableSetupColumn("External");
		ImGui::TableHeadersRow();
		for (int i = 0; i < 10; ++i) {
			int port = i / 8, bit = i % 8;
			bool out = (board_.pio.driven(port) >> bit) & 1, level = (board_.lines(port) >> bit) & 1;
			ImGui::PushID(i);
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
			ImGui::Text("P%c%d", 'A' + port, bit);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(out ? "output" : "input");
			ImGui::TableNextColumn();
			ImGui::TextColored(level ? kAccent : kDim, "%d", level);
			ImGui::TableNextColumn();
			int ext = static_cast<int>(board_.ext(port, bit));
			bool changed = ImGui::RadioButton("Z", &ext, 0);
			ImGui::SameLine();
			changed = ImGui::RadioButton("0", &ext, 1) || changed;
			ImGui::SameLine();
			changed = ImGui::RadioButton("1", &ext, 2) || changed;
			if (changed) {
				board_.set_ext(port, bit, static_cast<Board::Ext>(ext));
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	ImGui::Text("ARDY %d", board_.pio.ready(0));
	ImGui::SameLine();
	ImGui::Button("ASTB");
	ImGui::SetItemTooltip("Low as long as the button is pressed");
	bool strobe = !ImGui::IsItemActive();
	if (strobe != board_.pio.port(0).strobe) {
		board_.set_strobe(strobe);
	}
	uint32_t period = board_.ctc.period(0);
	ImGui::SameLine();
	ImGui::Text("ZC/TO0 %.1f Hz", period ? static_cast<double>(Board::kClock) / period : 0.0);
	ImGui::Checkbox("TX and RX shorted (loopback)", &board_.loopback_b);

	ImGui::SeparatorText("Power");
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
	ImGui::SliderFloat("Battery", &board_.battery, 3.0f, 4.2f, "%.2f V");
	ImGui::Checkbox("USB connected", &board_.usb);
	ImGui::TextColored(kDim, "These drive only the LEDs, the firmware can not read them");
}

void App::uart_window(int i)
{
	Terminal &term = terminal_[i];
	UartPeer &peer = board_.uart[i];

	if (ImGui::Button("Clear")) {
		term.clear();
	}
	ImGui::SameLine();
	if (ImGui::Button("Send file...")) {
		uart_file_ = i;
		open_dialog(Dialog::kUartFile);
	}
	if (!peer.tx.empty()) {
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) {
			peer.tx.clear();
		}
		ImGui::SameLine();
		ImGui::Text("%zu to send", peer.tx.size());
	}
	ImGui::SameLine();
	if (ImGui::Button("Options")) {
		ImGui::OpenPopup("options");
	}
	ImGui::SameLine();
	if (pty_[i].is_open()) {
		ImGui::TextColored(kDim, "%s", pty_[i].path().c_str());
		ImGui::SetItemTooltip("Click to copy. Use with picocom, minicom, sb...");
		if (ImGui::IsItemClicked()) {
			ImGui::SetClipboardText(pty_[i].path().c_str());
		}
	}
	else {
		ImGui::TextColored(kDim, "no pseudo terminal");
	}

	if (ImGui::BeginPopup("options")) {
		ImGui::Checkbox("Hex view", &term.hex);
		ImGui::Checkbox("Local echo", &term.local_echo);
		ImGui::Checkbox("Enter sends CR LF", &term.send_lf);
		if (ImGui::Checkbox("Pseudo terminal", &config_.pty[i])) {
			apply_config();
			(void)config_.save();
		}
		ImGui::Separator();
		ImGui::Checkbox("Follow SIO settings", &peer.automatic);
		ImGui::SetItemTooltip("Off: the other side uses 8N1 with the baud rate below,\nso wrong settings of the SIO or CTC give garbage, as in the hardware");
		ImGui::BeginDisabled(peer.automatic);
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
		if (ImGui::InputDouble("baud", &peer.baud, 0, 0, "%.0f")) {
			peer.baud = std::clamp(peer.baud, 50.0, 230400.0);
		}
		ImGui::EndDisabled();
		if (peer.framing_errors) {
			ImGui::Text("Framing errors: %u", peer.framing_errors);
		}
		ImGui::EndPopup();
	}

	ImGui::PushFont(mono_, 0);
	term.draw(0);
	ImGui::PopFont();
}

void App::log_window()
{
	if (ImGui::Button("Clear")) {
		board_.events.clear();
	}
	ImGui::SameLine();
	ImGui::TextColored(kDim, "Suspicious operations of the firmware");

	ImGui::BeginChild("list", ImVec2(0, 0), ImGuiChildFlags_Borders);
	ImGui::PushFont(mono_, 0);
	int id = 0;
	for (const Board::Event &e : board_.events) {
		char label[320];
		snprintf(label, sizeof(label), "%10.3f ms  %-20s %s", e.time * 1000.0 / Board::kClock, symbol_or_hex(e.pc).c_str(), e.text.c_str());
		ImGui::PushID(id++);
		if (ImGui::Selectable(label)) {
			goto_address(e.pc);
		}
		if (e.count > 1) {
			ImGui::SameLine();
			ImGui::TextColored(kDim, "x%u", e.count);
		}
		ImGui::PopID();
	}
	if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
		ImGui::SetScrollHereY(1.0f);
	}
	ImGui::PopFont();
	ImGui::EndChild();
}

void App::binding_row(const char *name, Binding &binding, int id)
{
	ImGui::PushID(id);
	ImGui::TableNextColumn();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(name);
	for (int i = 0; i < 2; ++i) {
		ImGui::TableNextColumn();
		ImGui::PushID(i);
		SDL_Keycode *key = &binding.key[i];
		bool active = capture_ == key;
		const char *label = active ? "press a key" : *key == SDLK_UNKNOWN ? "-" : SDL_GetKeyName(*key);
		if (active) {
			ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
		}
		if (ImGui::Button(label, ImVec2(ImGui::GetFontSize() * 8, 0))) {
			capture_ = active ? nullptr : key;
		}
		if (active) {
			ImGui::PopStyleColor();
		}
		ImGui::PopID();
	}
	ImGui::PopID();
}

void App::settings_window()
{
	if (!settings_open_) {
		capture_ = nullptr;
		return;
	}

	ImGuiIO &io = ImGui::GetIO();
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 32, ImGui::GetFontSize() * 40), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x / 2, io.DisplaySize.y / 2), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
	if (ImGui::Begin("Settings", &settings_open_, ImGuiWindowFlags_NoDocking) && ImGui::BeginTabBar("tabs")) {
		if (ImGui::BeginTabItem("Machine")) {
			bool changed = false;
			ImGui::SeparatorText("Files");
			changed |= ImGui::Checkbox("Reload the ROM when the file changes", &config_.auto_reload);
			changed |= ImGui::Checkbox("Run after opening a ROM", &config_.run_on_load);
			ImGui::Text("I2C EEPROM: %s", config_.eeprom_file().c_str());

			ImGui::SeparatorText("Power up");
			static const char *const inits[] = { "Zeros", "Constant value", "Random" };
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9);
			changed |= ImGui::Combo("RAM contents", &config_.ram_init, inits, 3);
			if (config_.ram_init == 1) {
				ImGui::SameLine();
				ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
				changed |= ImGui::InputInt("##fill", &config_.ram_fill, 0, 0, ImGuiInputTextFlags_CharsHexadecimal);
				config_.ram_fill &= 0xff;
			}
			changed |= ImGui::Checkbox("Reset pulse length as in the hardware (242 ms)", &config_.reset_delay);
			changed |= ImGui::Checkbox("ROM write protection (SDP) on after loading", &config_.rom_protect);

			ImGui::SeparatorText("Keyboard");
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
			changed |= ImGui::SliderInt("Contact bounce", &config_.bounce_ms, 0, 50, config_.bounce_ms ? "%d ms" : "off");
			if (changed) {
				apply_config();
				(void)config_.save();
			}
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem("Keys")) {
			ImGui::TextColored(kDim, "Click a field and press a key, Esc clears it");
			if (ImGui::Button("Restore defaults")) {
				capture_ = nullptr;
				config_.default_keys();
				(void)config_.save();
			}
			if (ImGui::BeginTable("keys", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
				ImGui::TableSetupScrollFreeze(0, 1);
				ImGui::TableSetupColumn("Function", 0, ImGui::GetFontSize() * 9);
				ImGui::TableSetupColumn("Key");
				ImGui::TableSetupColumn("Alternative");
				ImGui::TableHeadersRow();
				for (int i = 0; i < Keyboard::kKeys; ++i) {
					binding_row(Keyboard::name(i), config_.keys[i], i);
				}
				for (size_t i = 0; i < config_.actions.size(); ++i) {
					binding_row(action_name(static_cast<Action>(i)), config_.actions[i], 100 + i);
				}
				ImGui::EndTable();
			}
			ImGui::EndTabItem();
		}
		else {
			capture_ = nullptr;
		}
		ImGui::EndTabBar();
	}
	ImGui::End();
}
