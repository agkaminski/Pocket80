/* Pocket80 simulator - built-in serial terminal */

#include "terminal.h"

#include <cstdio>

#include <SDL3/SDL.h>

#include "imgui.h"

void Terminal::put(uint8_t c)
{
	raw_.push_back(c);
	if (raw_.size() > 16384) {
		raw_.pop_front();
	}
	scroll_ = true;

	/* Skip ANSI escape sequences, there is no cursor addressing */
	if (escape_ == 1) {
		escape_ = (c == '[') ? 2 : 0;
		return;
	}
	if (escape_ == 2) {
		if (c >= 0x40 && c <= 0x7e) {
			escape_ = 0;
		}
		return;
	}

	std::string &line = lines_.back();
	switch (c) {
	case 0x1b:
		escape_ = 1;
		break;
	case '\r':
		column_ = 0;
		break;
	case '\n':
		lines_.emplace_back();
		column_ = 0;
		if (lines_.size() > 2000) {
			lines_.pop_front();
		}
		break;
	case '\b':
		column_ -= column_ > 0;
		break;
	case '\t':
		do {
			put(' ');
		} while (column_ % 8);
		break;
	default:
		if (c < 0x20) {
			break;
		}
		if (line.size() <= column_) {
			line.resize(column_ + 1, ' ');
		}
		line[column_++] = (c < 0x7f) ? c : '?';
		break;
	}
}

void Terminal::clear()
{
	lines_.assign(1, "");
	raw_.clear();
	column_ = 0;
	escape_ = 0;
}

bool Terminal::key(const SDL_KeyboardEvent &event, std::deque<uint8_t> &out)
{
	std::string text;

	if (event.key == SDLK_V && (event.mod & SDL_KMOD_CTRL) && (event.mod & SDL_KMOD_SHIFT)) {
		char *clip = SDL_GetClipboardText();
		for (const char *p = clip; p && *p; ++p) {
			text += (*p == '\n') ? '\r' : *p;
		}
		SDL_free(clip);
	}
	else {
		switch (event.key) {
		case SDLK_RETURN:
		case SDLK_KP_ENTER: text = send_lf ? "\r\n" : "\r"; break;
		case SDLK_BACKSPACE: text = "\b"; break;
		case SDLK_DELETE: text = "\x7f"; break;
		case SDLK_TAB: text = "\t"; break;
		case SDLK_ESCAPE: text = "\x1b"; break;
		case SDLK_UP: text = "\x1b[A"; break;
		case SDLK_DOWN: text = "\x1b[B"; break;
		case SDLK_RIGHT: text = "\x1b[C"; break;
		case SDLK_LEFT: text = "\x1b[D"; break;
		default: {
			/* Character on the key in the current layout */
			SDL_Keycode c = SDL_GetKeyFromScancode(event.scancode, event.mod, false);
			if (c >= 0x20 && c < 0x7f) {
				if ((event.mod & SDL_KMOD_CTRL) && event.key >= SDLK_A && event.key <= SDLK_Z) {
					c = event.key & 0x1f;
				}
				text = static_cast<char>(c);
			}
			break;
		}
		}
	}

	for (char c : text) {
		out.push_back(c);
		if (local_echo) {
			put(c);
		}
	}
	return !text.empty();
}

void Terminal::draw(float height)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(12, 14, 16, 255));
	ImGui::PushStyleColor(ImGuiCol_Border, focused_ ? IM_COL32(230, 110, 30, 255) : IM_COL32(70, 70, 75, 255));
	ImGui::BeginChild("text", ImVec2(0, height), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);

	if (hex) {
		int rows = (static_cast<int>(raw_.size()) + 15) / 16;
		ImGuiListClipper clipper;
		clipper.Begin(rows);
		while (clipper.Step()) {
			for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
				char text[80];
				int pos = 0;
				for (int i = 0; i < 16; ++i) {
					size_t at = row * 16 + i;
					pos += at < raw_.size() ? snprintf(text + pos, 4, "%02x ", raw_[at]) : snprintf(text + pos, 4, "   ");
				}
				for (size_t at = row * 16; at < raw_.size() && at < row * 16 + 16u; ++at) {
					text[pos++] = (raw_[at] >= 0x20 && raw_[at] < 0x7f) ? raw_[at] : '.';
				}
				ImGui::TextUnformatted(text, text + pos);
			}
		}
	}
	else {
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(lines_.size()));
		while (clipper.Step()) {
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
				if (i == static_cast<int>(lines_.size()) - 1) {
					/* Cursor */
					ImVec2 pos = ImGui::GetCursorScreenPos();
					float w = ImGui::CalcTextSize("M").x, h = ImGui::GetTextLineHeight();
					pos.x += w * column_;
					ImU32 color = focused_ ? IM_COL32(230, 110, 30, 200) : IM_COL32(120, 120, 120, 120);
					ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), color);
				}
				ImGui::TextUnformatted(lines_[i].c_str());
			}
		}
	}

	if (scroll_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - ImGui::GetTextLineHeight() * 3) {
		ImGui::SetScrollHereY(1.0f);
	}
	scroll_ = false;

	if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
		ImGui::SetWindowFocus();
	}
	focused_ = ImGui::IsWindowFocused();
	ImGui::EndChild();
	ImGui::PopStyleColor(2);
}
