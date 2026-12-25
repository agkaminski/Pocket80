/* Pocket80 simulator - CPU, disassembly, memory and breakpoint windows */

#include "app.h"

#include <algorithm>
#include <cctype>

#include "imgui_stdlib.h"
#include "imgui_memory_editor.h"

static const ImVec4 kDim(0.55f, 0.57f, 0.6f, 1);
static const ImVec4 kAccent(0.95f, 0.55f, 0.2f, 1);
static const ImVec4 kSymbol(0.55f, 0.8f, 0.6f, 1);

void App::cpu_window()
{
	z80_t &c = board_.cpu;
	bool locked = running_ || !board_.power() || board_.in_reset();

	ImGui::PushFont(mono_, 0);
	ImGui::BeginDisabled(locked);

	auto reg16 = [&](const char *name, uint16_t &val) {
		ImGui::PushID(name);
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(kDim, "%-3s", name);
		ImGui::SameLine(0, 4);
		ImGui::SetNextItemWidth(ImGui::CalcTextSize("0000").x + ImGui::GetStyle().FramePadding.x * 2);
		bool changed = ImGui::InputScalar("##v", ImGuiDataType_U16, &val, nullptr, nullptr, "%04X",
			ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::PopID();
		return changed;
	};

	if (ImGui::BeginTable("regs", 4, ImGuiTableFlags_SizingFixedFit)) {
		uint16_t pc = board_.pc();
		ImGui::TableNextColumn();
		if (reg16("PC", pc)) {
			board_.set_pc(pc);
			dis_follow_ = true;
		}
		ImGui::TableNextColumn(); reg16("AF", c.af);
		ImGui::TableNextColumn(); reg16("AF'", c.af2);
		ImGui::TableNextColumn(); reg16("IX", c.ix);
		ImGui::TableNextColumn(); reg16("SP", c.sp);
		ImGui::TableNextColumn(); reg16("BC", c.bc);
		ImGui::TableNextColumn(); reg16("BC'", c.bc2);
		ImGui::TableNextColumn(); reg16("IY", c.iy);
		ImGui::TableNextColumn(); reg16("WZ", c.wz);
		ImGui::TableNextColumn(); reg16("DE", c.de);
		ImGui::TableNextColumn(); reg16("DE'", c.de2);
		ImGui::TableNextColumn(); reg16("IR", c.ir);
		ImGui::TableNextColumn();
		ImGui::TableNextColumn(); reg16("HL", c.hl);
		ImGui::TableNextColumn(); reg16("HL'", c.hl2);
		ImGui::TableNextColumn();
		ImGui::EndTable();
	}

	static const char flag_names[] = "SZYHXPNC";
	for (int i = 0; i < 8; ++i) {
		if (i) {
			ImGui::SameLine(0, 3);
		}
		uint8_t bit = 0x80 >> i;
		bool set = c.f & bit;
		ImGui::PushID(i);
		ImGui::PushStyleColor(ImGuiCol_Text, set ? kAccent : kDim);
		char name[2] = { flag_names[i], 0 };
		if (ImGui::Button(name)) {
			c.f ^= bit;
		}
		ImGui::PopStyleColor();
		ImGui::PopID();
	}
	ImGui::EndDisabled();
	ImGui::SameLine(0, 16);
	ImGui::Text("IM%d  %s%s", c.im, c.iff1 ? "EI" : "DI", (c.pins & Z80_HALT) ? "  HALT" : "");

	double ms = board_.now() * 1000.0 / Board::kClock;
	ImGui::TextColored(kDim, "T %llu  %.3f ms", static_cast<unsigned long long>(board_.now()), ms);
	if (!symbols_.empty()) {
		ImGui::SameLine();
		ImGui::TextColored(kSymbol, "%s", symbols_.nearest(board_.pc()).c_str());
	}

	ImGui::SeparatorText("Stack");
	for (int i = 0; i < 6; ++i) {
		uint16_t addr = c.sp + i * 2;
		uint16_t val = board_.peek(addr) | (board_.peek(addr + 1) << 8);
		ImGui::TextColored(kDim, "%04X", addr);
		ImGui::SameLine();
		ImGui::Text("%s", symbol_or_hex(val).c_str());
		if (ImGui::IsItemClicked()) {
			goto_address(val);
		}
	}
	ImGui::PopFont();
}

void App::goto_address(uint16_t addr)
{
	dis_top_ = align_before(addr, 4);
	dis_follow_ = false;
}

int App::disassemble_at(uint16_t addr, std::string &text)
{
	return std::max(1, disassemble(addr, [this](uint16_t a) { return board_.peek(a); }, text));
}

/* Find an address about the given number of instructions back, from which
 * linear disassembly hits addr */
uint16_t App::align_before(uint16_t addr, int lines)
{
	std::string text;

	for (int back = std::min(lines * 4, static_cast<int>(addr)); back > 0; --back) {
		uint16_t a = addr - back;
		int count = 0;
		while (a < addr && addr - a <= back) {
			a += disassemble_at(a, text);
			++count;
		}
		if (a == addr && count <= lines) {
			return addr - back;
		}
	}
	return addr;
}

void App::disassembly_window()
{
	float em = ImGui::GetFontSize();
	ImGui::SetNextItemWidth(em * 10);
	bool go = ImGui::InputTextWithHint("##goto", "address or symbol", &goto_text_, ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::SameLine();
	if (ImGui::Button("Go") || go) {
		uint16_t addr;
		if (symbols_.resolve(goto_text_, addr)) {
			goto_address(addr);
		}
		else {
			message("Unknown address or symbol: " + goto_text_, true);
		}
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(symbols_.empty());
	if (ImGui::Button("Symbols")) {
		ImGui::OpenPopup("symbols");
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::Checkbox("Follow PC", &dis_follow_);

	if (ImGui::BeginPopup("symbols")) {
		static ImGuiTextFilter filter;
		if (ImGui::IsWindowAppearing()) {
			ImGui::SetKeyboardFocusHere();
		}
		filter.Draw("##filter", em * 16);
		ImGui::BeginChild("list", ImVec2(em * 22, em * 20));
		for (auto &sym : symbols_.all()) {
			if (!filter.PassFilter(sym.first.c_str())) {
				continue;
			}
			char label[300];
			snprintf(label, sizeof(label), "%04X  %s", sym.second, sym.first.c_str());
			if (ImGui::Selectable(label)) {
				goto_address(sym.second);
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::EndChild();
		ImGui::EndPopup();
	}

	ImGui::BeginChild("code", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoScrollbar);
	ImGui::PushFont(mono_, 0);

	float row = ImGui::GetTextLineHeightWithSpacing();
	int lines = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().y / row));
	uint16_t pc = board_.pc();
	std::string text;

	if (ImGui::IsWindowHovered()) {
		int wheel = static_cast<int>(ImGui::GetIO().MouseWheel * 3);
		if (wheel) {
			dis_follow_ = false;
		}
		for (; wheel < 0; ++wheel) {
			dis_top_ += disassemble_at(dis_top_, text);
		}
		if (wheel > 0) {
			dis_top_ = align_before(dis_top_, wheel);
		}
	}

	if (dis_follow_ && !running_) {
		/* Scroll only if PC leaves the view */
		bool visible = false;
		uint16_t a = dis_top_;
		for (int i = 0; i < lines - 2; ++i) {
			visible = visible || a == pc;
			a += disassemble_at(a, text);
		}
		if (!visible) {
			dis_top_ = align_before(pc, lines / 4);
		}
	}

	ImDrawList *draw = ImGui::GetWindowDrawList();
	float w = ImGui::CalcTextSize("0").x;
	uint16_t addr = dis_top_;
	for (int i = 0; i < lines; ++i) {
		const std::string *label = symbols_.at(addr);
		if (label) {
			ImGui::TextColored(kSymbol, "%s:", label->c_str());
			if (++i >= lines) {
				break;
			}
		}

		int len = disassemble_at(addr, text);
		ImVec2 pos = ImGui::GetCursorScreenPos();
		float right = pos.x + ImGui::GetContentRegionAvail().x;

		ImGui::PushID(addr);
		if (ImGui::InvisibleButton("line", ImVec2(std::max(1.0f, right - pos.x), ImGui::GetTextLineHeight()))) {
			board_.flags[addr] ^= Board::kExec;
		}
		if (ImGui::BeginPopupContextItem("context")) {
			if (ImGui::MenuItem("Run to here", nullptr, false, !running_ && board_.power())) {
				board_.run_to(addr);
				running_ = true;
			}
			if (ImGui::MenuItem("Set PC here", nullptr, false, !running_ && board_.power())) {
				board_.set_pc(addr);
			}
			if (ImGui::MenuItem("Show in memory")) {
				mem_space_ = 0;
				mem_edit_->GotoAddrAndHighlight(addr, addr + len);
			}
			ImGui::EndPopup();
		}
		bool hovered = ImGui::IsItemHovered();
		ImGui::PopID();

		float h = ImGui::GetTextLineHeight();
		if (addr == pc && !running_) {
			draw->AddRectFilled(ImVec2(pos.x, pos.y - 1), ImVec2(right, pos.y + h + 1), IM_COL32(214, 106, 30, 70), 2);
		}
		else if (hovered) {
			draw->AddRectFilled(ImVec2(pos.x, pos.y - 1), ImVec2(right, pos.y + h + 1), IM_COL32(255, 255, 255, 14), 2);
		}
		if (board_.flags[addr] & Board::kExec) {
			draw->AddCircleFilled(ImVec2(pos.x + w, pos.y + h / 2), h * 0.32f, IM_COL32(225, 60, 50, 255));
		}

		char bytes[16] = "", head[8];
		for (int b = 0; b < len && b < 4; ++b) {
			snprintf(bytes + b * 3, 4, "%02X ", board_.peek(addr + b));
		}
		snprintf(head, sizeof(head), "%04X", addr);
		draw->AddText(ImVec2(pos.x + w * 2.5f, pos.y), ImGui::GetColorU32(kDim), head);
		draw->AddText(ImVec2(pos.x + w * 8, pos.y), IM_COL32(110, 115, 122, 255), bytes);
		draw->AddText(ImVec2(pos.x + w * 21, pos.y), ImGui::GetColorU32(ImGuiCol_Text), text.c_str());

		/* Name the 16-bit operand: "1234h" */
		size_t h_pos = text.rfind('h');
		if (h_pos != std::string::npos && h_pos >= 4 &&
				std::all_of(text.begin() + h_pos - 4, text.begin() + h_pos, [](unsigned char ch) { return isxdigit(ch); })) {
			uint16_t target = strtoul(text.substr(h_pos - 4, 4).c_str(), nullptr, 16);
			const std::string *sym = symbols_.at(target);
			if (sym) {
				draw->AddText(ImVec2(pos.x + w * 41, pos.y), ImGui::GetColorU32(kSymbol), sym->c_str());
			}
		}
		addr += len;
	}

	ImGui::PopFont();
	ImGui::EndChild();
}

void App::memory_window()
{
	static const char *const spaces[] = { "CPU memory", "I2C EEPROM" };

	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
	ImGui::Combo("##space", &mem_space_, spaces, 2);
	ImGui::SameLine();
	if (ImGui::Button("Save dump...")) {
		open_dialog(mem_space_ ? Dialog::kSaveEeprom : Dialog::kSaveAll);
	}
	if (mem_space_ == 0) {
		for (auto &where : { std::pair<const char *, uint16_t>("PC", board_.pc()), { "SP", board_.cpu.sp }, { "HL", board_.cpu.hl } }) {
			ImGui::SameLine();
			if (ImGui::Button(where.first)) {
				mem_edit_->GotoAddrAndHighlight(where.second, where.second + 1);
			}
		}
	}

	ImGui::PushFont(mono_, 0);
	mem_edit_->OptShowDataPreview = false;
	mem_edit_->OptShowOptions = true;
	mem_edit_->UserData = this;
	if (mem_space_ == 0) {
		mem_edit_->ReadFn = [](const ImU8 *, size_t off, void *arg) -> ImU8 {
			return static_cast<App *>(arg)->board_.peek(off);
		};
		mem_edit_->WriteFn = [](ImU8 *, size_t off, ImU8 val, void *arg) {
			static_cast<App *>(arg)->board_.poke(off, val);
		};
		mem_edit_->BgColorFn = [](const ImU8 *, size_t off, void *arg) -> ImU32 {
			App *app = static_cast<App *>(arg);
			if (app->board_.flags[off & 0xffff]) {
				return IM_COL32(200, 50, 40, 110);
			}
			if (!app->running_ && off == app->board_.pc()) {
				return IM_COL32(214, 106, 30, 140);
			}
			if (!app->running_ && off == app->board_.cpu.sp) {
				return IM_COL32(60, 130, 200, 140);
			}
			return 0;
		};
		mem_edit_->DrawContents(board_.ram.data(), 0x10000);
	}
	else {
		mem_edit_->ReadFn = nullptr;
		mem_edit_->BgColorFn = nullptr;
		mem_edit_->WriteFn = [](ImU8 *mem, size_t off, ImU8 val, void *arg) {
			mem[off] = val;
			static_cast<App *>(arg)->board_.eeprom.modified = true;
		};
		mem_edit_->DrawContents(board_.eeprom.data.data(), board_.eeprom.data.size());
	}
	ImGui::PopFont();
}

void App::breakpoints_window()
{
	static const char *const kinds[] = { "Execute", "Memory read", "Memory write", "I/O read", "I/O write" };

	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
	ImGui::Combo("##kind", &break_kind_, kinds, IM_ARRAYSIZE(kinds));
	ImGui::SameLine();
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
	bool add = ImGui::InputTextWithHint("##addr", "address or symbol", &break_text_, ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::SameLine();
	if (ImGui::Button("Add") || add) {
		uint16_t addr;
		if (!symbols_.resolve(break_text_, addr) || (break_kind_ >= 3 && addr > 0xff)) {
			message("Invalid breakpoint address: " + break_text_, true);
		}
		else if (break_kind_ < 3) {
			board_.flags[addr] |= 1 << break_kind_;
			break_text_.clear();
		}
		else {
			board_.io_flags[addr] |= 1 << (break_kind_ - 2);
			break_text_.clear();
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Clear all")) {
		board_.flags.fill(0);
		board_.io_flags.fill(0);
	}

	auto row = [&](uint8_t &flags, int bit, int kind, int addr, bool io) {
		if (!(flags & bit)) {
			return;
		}
		ImGui::PushID(addr * 8 + kind);
		if (ImGui::SmallButton("x")) {
			flags &= ~bit;
		}
		ImGui::SameLine();
		ImGui::PushFont(mono_, 0);
		char hex[8];
		snprintf(hex, sizeof(hex), "%02X", addr);
		std::string label = (io ? hex : symbol_or_hex(addr)) + "  " + kinds[kind];
		if (ImGui::Selectable(label.c_str()) && !io) {
			goto_address(addr);
		}
		ImGui::PopFont();
		ImGui::PopID();
	};
	ImGui::BeginChild("list");
	for (int addr = 0; addr < 0x10000; ++addr) {
		if (board_.flags[addr]) {
			for (int k = 0; k < 3; ++k) {
				row(board_.flags[addr], 1 << k, k, addr, false);
			}
		}
	}
	for (int port = 0; port < 0x100; ++port) {
		row(board_.io_flags[port], Board::kRead, 3, port, true);
		row(board_.io_flags[port], Board::kWrite, 4, port, true);
	}

	if (!running_ && board_.power() && ImGui::TreeNode("Last executed instructions")) {
		ImGui::PushFont(mono_, 0);
		for (int i = 1; i <= 64; ++i) {
			uint16_t addr = board_.history[static_cast<uint8_t>(board_.history_pos - i)];
			std::string text;
			disassemble_at(addr, text);
			ImGui::PushID(i);
			if (ImGui::Selectable((symbol_or_hex(addr) + "  " + text).c_str())) {
				goto_address(addr);
			}
			ImGui::PopID();
		}
		ImGui::PopFont();
		ImGui::TreePop();
	}
	ImGui::EndChild();
}
