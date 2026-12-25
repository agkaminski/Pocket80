/* Pocket80 simulator - drawing of the computer
 *
 * Everything is vector graphics in board millimeters. Copper and silkscreen
 * come from the KiCad project, see pcb_data.h.
 */

#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "pcb_data.h"

/* Stroke font for the silkscreen, grid 4x6, "xy" pairs, space - pen up */
static const char *glyph(char c)
{
	switch (c) {
	case '0': return "103041453616050110";
	case '1': return "022026";
	case '2': return "01103041420646";
	case '3': return "01103041423313 334445361605";
	case '4': return "36300444";
	case '5': return "400003324344361605";
	case '6': return "30100105163645443303";
	case '7': return "004016";
	case '8': return "103041423313020110 130405163645443313";
	case '9': return "1636454130100102133343";
	case 'A': return "062046 1434";
	case 'B': return "00063645443303 0030414233";
	case 'C': return "4130100105163645";
	case 'D': return "00062644422000";
	case 'E': return "40000646 0333";
	case 'F': return "400006 0333";
	case 'G': return "413010010516364543 4323";
	case 'H': return "0006 4046 0343";
	case 'I': return "2026";
	case 'K': return "0006 4003 1346";
	case 'L': return "000646";
	case 'N': return "06004640";
	case 'O': return "103041453616050110";
	case 'P': return "06003041423303";
	case 'R': return "06003041423303 2346";
	case'S':return"413010010213334445361605";
	case 'T': return "0040 2026";
	case 'U': return "000516364540";
	case 'V': return "002640";
	case 'c': return "4332120305163645";
	case 'e': return "04444332120305163645";
	case 'k': return "0006 3204 1436";
	case 'o': return "123243453616050312";
	case 't': return "10152636 0232";
	case 'v': return "022642";
	case '!': return "2024 2526";
	case '.': return "2526";
	default: return "";
	}
}

/* DL1414 segments */
enum : uint32_t {
	A1 = 1 << 0, A2 = 1 << 1, B = 1 << 2, C = 1 << 3, D1 = 1 << 4, D2 = 1 << 5, E = 1 << 6, F = 1 << 7,
	G1 = 1 << 8, G2 = 1 << 9, H = 1 << 10, I = 1 << 11, J = 1 << 12, K = 1 << 13, L = 1 << 14, M = 1 << 15,
	DP = 1 << 16,
	A = A1 | A2, D = D1 | D2, G = G1 | G2,
};

static const uint32_t segments[64] = {
	0, I | DP, F | I, B | C | D | G | I | L, A | F | G | C | D | I | L, A1 | F | I | G | J | K | C | D2 | L,
	A1 | H | I | G1 | E | D | M, J, J | M, H | K, G | H | I | J | K | L | M, G | I | L, K, G, DP, J | K,
	A | B | C | D | E | F, B | C, A | B | G | E | D, A | B | G | C | D, F | G | B | C, A | F | G | C | D,
	A | F | G | C | D | E, A | B | C, A | B | C | D | E | F | G, A | B | C | D | F | G,
	I | L, I | K, J | M | G1, G | D, H | K | G2, A | B | G2 | L,
	A | B | D | E | F | G2 | I, A | B | C | E | F | G, A | B | C | D | I | L | G2, A | D | E | F,
	A | B | C | D | I | L, A | D | E | F | G, A | E | F | G, A | C | D | E | F | G2, B | C | E | F | G,
	A | D | I | L, B | C | D | E, E | F | G1 | J | M, D | E | F, B | C | E | F | H | J, B | C | E | F | H | M,
	A | B | C | D | E | F, A | B | E | F | G, A | B | C | D | E | F | M, A | B | E | F | G | M, A | F | G | C | D,
	A | I | L, B | C | D | E | F, E | F | J | K, B | C | E | F | K | M, H | J | K | M, H | J | L, A | J | K | D,
	A2 | D2 | I | L, H | M, A1 | D1 | I | L, K | M, D,
};

namespace {

struct View {
	ImDrawList *draw;
	ImVec2 origin;
	float scale;

	ImVec2 at(float x, float y) const { return ImVec2(origin.x + (x - pcb::kLeft) * scale, origin.y + (y - pcb::kTop) * scale); }
	void rect(float x1, float y1, float x2, float y2, ImU32 color, float round = 0) const
	{
		draw->AddRectFilled(at(x1, y1), at(x2, y2), color, round * scale);
	}
	void box(float cx, float cy, float w, float h, ImU32 color, float round = 0) const
	{
		rect(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2, color, round);
	}
	void line(float x1, float y1, float x2, float y2, ImU32 color, float width) const
	{
		draw->AddLine(at(x1, y1), at(x2, y2), color, std::max(1.0f, width * scale));
	}
	void circle(float x, float y, float r, ImU32 color) const { draw->AddCircleFilled(at(x, y), r * scale, color); }

	/* Soft light around a point */
	void glow(float x, float y, float radius, int r, int g, int b, float level) const
	{
		const int steps = 14;
		for (int i = 0; i < steps; ++i) {
			float k = 1.0f - static_cast<float>(i) / steps;
			int alpha = static_cast<int>(level * 14 * (1.2f - k));
			draw->AddCircleFilled(at(x, y), radius * k * scale, IM_COL32(r, g, b, alpha), 32);
		}
	}
};

}

static ImU32 mix(ImU32 a, ImU32 b, float t)
{
	ImVec4 x = ImGui::ColorConvertU32ToFloat4(a), y = ImGui::ColorConvertU32ToFloat4(b);
	return ImGui::ColorConvertFloat4ToU32(ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t, x.w + (y.w - x.w) * t));
}

static void silk_text(const View &v, const pcb::Text &t, ImU32 color)
{
	const float advance = 1.0f;
	float length = strlen(t.text) * advance - 0.25f;
	float start = t.align < 0 ? 0 : t.align > 0 ? -length : -length / 2;

	for (const char *p = t.text; *p; ++p, start += advance) {
		ImVec2 prev;
		bool pen = false;
		for (const char *g = glyph(*p); g[0] && g[1]; ) {
			if (g[0] == ' ') {
				pen = false;
				++g;
				continue;
			}
			float x = (start + (g[0] - '0') * 0.18f) * t.size;
			float y = ((g[1] - '0') / 6.0f - 0.5f) * t.size;
			ImVec2 pos = t.vertical ? v.at(t.x + y, t.y - x) : v.at(t.x + x, t.y + y);
			if (pen) {
				v.draw->AddLine(prev, pos, color, std::max(1.0f, t.thickness * v.scale));
			}
			prev = pos;
			pen = true;
			g += 2;
		}
	}
}

static void draw_pcb(const View &v)
{
	const ImU32 orange = IM_COL32(232, 104, 22, 255), silk = IM_COL32(222, 226, 218, 235);
	float l = pcb::kLeft, t = pcb::kTop, r = pcb::kRight, b = pcb::kBottom;

	/* Case */
	v.rect(l - 1.8f, t - 1.2f, r + 2.6f, b + 3.0f, IM_COL32(0, 0, 0, 70), 7);
	v.rect(l - 2.2f, t - 2.2f, r + 2.2f, b + 2.2f, IM_COL32(178, 74, 12, 255), 7);
	v.rect(l - 2.0f, t - 2.2f, r + 1.9f, b + 1.8f, orange, 6.8f);
	v.rect(l - 0.45f, t - 0.45f, r + 0.45f, b + 0.45f, IM_COL32(120, 50, 10, 255), 5.4f);

	/* Board */
	v.rect(l, t, r, b, IM_COL32(20, 72, 46, 255), 5.08f);
	for (const pcb::Track &s : pcb::tracks) {
		v.line(s.x1, s.y1, s.x2, s.y2, IM_COL32(13, 52, 33, 255), s.width + 0.36f);
	}
	for (const pcb::Track &s : pcb::tracks) {
		v.line(s.x1, s.y1, s.x2, s.y2, IM_COL32(27, 86, 55, 255), s.width);
	}
	for (const pcb::Via &s : pcb::vias) {
		v.circle(s.x, s.y, s.size / 2, IM_COL32(32, 96, 62, 255));
		v.circle(s.x, s.y, s.size / 5, IM_COL32(13, 48, 31, 255));
	}
	for (const pcb::Pad &p : pcb::pads) {
		ImU32 tin = IM_COL32(178, 182, 180, 255);
		float round = p.round ? std::min(p.w, p.h) / 2 : 0.2f;
		v.box(p.x, p.y, p.w, p.h, tin, round);
		if (p.drill > 0) {
			v.box(p.x, p.y, p.drill + p.w - std::min(p.w, p.h), p.drill + p.h - std::min(p.w, p.h), IM_COL32(40, 42, 40, 255), p.drill / 2);
		}
	}

	/* Silkscreen */
	for (const pcb::Track &s : pcb::silk_lines) {
		v.line(s.x1, s.y1, s.x2, s.y2, silk, s.width);
	}
	static ImVec2 points[1024];
	for (const pcb::Poly &p : pcb::silk_polys) {
		int count = std::min(p.count, IM_ARRAYSIZE(points));
		for (int i = 0; i < count; ++i) {
			points[i] = v.at(pcb::silk_points[p.first + i].x, pcb::silk_points[p.first + i].y);
		}
		v.draw->AddConcavePolyFilled(points, count, silk);
	}
	for (const pcb::Text &s : pcb::silk_texts) {
		silk_text(v, s, silk);
	}
}

static void draw_part(const View &v, const pcb::Part &p)
{
	const ImU32 metal = IM_COL32(196, 198, 200, 255);
	bool vertical = p.angle % 180 == 90;

	/* 2x1.25 mm body with metal ends */
	auto chip = [&](ImU32 body, float w, float h, float end) {
		if (vertical) {
			v.box(p.x, p.y, h, w, metal, 0.12f);
			v.box(p.x, p.y, h, w - 2 * end, body);
		}
		else {
			v.box(p.x, p.y, w, h, metal, 0.12f);
			v.box(p.x, p.y, w - 2 * end, h, body);
		}
	};

	if (p.ref[0] == 'C') {
		chip(IM_COL32(168, 138, 98, 255), 2.0f, 1.25f, 0.4f);
	}
	else if (p.ref[0] == 'R') {
		chip(IM_COL32(28, 28, 32, 255), 2.0f, 1.25f, 0.35f);
	}
	else if (p.ref[0] == 'H') {
		/* Phillips screw */
		v.circle(p.x, p.y, 3.2f, IM_COL32(92, 94, 96, 255));
		v.circle(p.x, p.y, 2.95f, IM_COL32(186, 188, 190, 255));
		v.circle(p.x - 0.3f, p.y - 0.3f, 2.3f, IM_COL32(208, 210, 212, 255));
		v.line(p.x - 1.2f, p.y - 0.7f, p.x + 1.2f, p.y + 0.7f, IM_COL32(66, 68, 70, 255), 0.7f);
		v.line(p.x + 0.7f, p.y - 1.2f, p.x - 0.7f, p.y + 1.2f, IM_COL32(66, 68, 70, 255), 0.7f);
	}
	else if (strcmp(p.ref, "D2") == 0 || strcmp(p.ref, "D3") == 0 || strcmp(p.ref, "D4") == 0 || strcmp(p.ref, "D5") == 0) {
		chip(IM_COL32(176, 92, 48, 255), 3.5f, 1.45f, 0.5f);
		v.box(p.x, p.y + 0.8f, 1.45f, 0.4f, IM_COL32(24, 24, 26, 255));
	}
	else if (strcmp(p.ref, "U16") == 0) {
		v.box(p.x, p.y, 8.65f, 3.9f, IM_COL32(34, 35, 38, 255), 0.2f);
		v.circle(p.x - 3.6f, p.y + 1.2f, 0.35f, IM_COL32(60, 62, 66, 255));
		pcb::Text name = { "74HC74", p.x, p.y, 1.0f, 0.1f, 0, 0 };
		silk_text(v, name, IM_COL32(130, 132, 136, 255));
	}
	else if (strcmp(p.ref, "LS1") == 0) {
		v.box(p.x + 0.25f, p.y + 0.35f, 12, 12, IM_COL32(0, 0, 0, 90), 0.4f);
		v.box(p.x, p.y, 12, 12, IM_COL32(26, 27, 29, 255), 0.4f);
		v.rect(p.x - 5.7f, p.y - 5.7f, p.x + 5.7f, p.y - 5.4f, IM_COL32(58, 60, 64, 255));
	}
}

static void draw_led(const View &v, float x, float y, bool vertical, ImU32 dark, int r, int g, int b, float level)
{
	float w = vertical ? 1.25f : 2.0f, h = vertical ? 2.0f : 1.25f;

	v.box(x, y, w, h, IM_COL32(206, 208, 206, 255), 0.12f);
	/* The eye is not linear */
	level = std::sqrt(std::clamp(level, 0.0f, 1.0f));
	ImU32 lit = IM_COL32(std::min(255, r + 70), std::min(255, g + 70), std::min(255, b + 70), 255);
	float iw = vertical ? w : w - 0.8f, ih = vertical ? h - 0.8f : h;
	v.box(x, y, iw, ih, mix(dark, lit, level), 0.15f);
	if (level > 0.02f) {
		v.glow(x, y, 4.0f, r, g, b, level);
	}
}

static void draw_digit(const View &v, float cx, float cy, uint8_t code, bool power)
{
	uint32_t seg = (power && code >= 0x20 && code < 0x60) ? segments[code - 0x20] : 0;
	const float w = 1.15f, h = 1.8f; /* half of the character size */

	/* Magnifying lens */
	v.box(cx, cy, 3.7f, 5.1f, IM_COL32(58, 22, 24, 255), 1.2f);
	v.box(cx, cy, 3.4f, 4.8f, IM_COL32(74, 42, 42, 255), 1.1f);
	v.box(cx, cy, 2.6f, 3.9f, IM_COL32(58, 38, 38, 255), 0.5f);
	v.line(cx - 1.0f, cy - 2.15f, cx + 0.6f, cy - 2.15f, IM_COL32(255, 220, 220, 45), 0.18f);

	const struct { uint32_t bit; float x1, y1, x2, y2; } shape[] = {
		{ A1, -w, -h, 0, -h }, { A2, 0, -h, w, -h }, { B, w, -h, w, 0 }, { C, w, 0, w, h },
		{ D1, -w, h, 0, h }, { D2, 0, h, w, h }, { E, -w, 0, -w, h }, { F, -w, -h, -w, 0 },
		{ G1, -w, 0, 0, 0 }, { G2, 0, 0, w, 0 }, { H, -w, -h, 0, 0 }, { I, 0, -h, 0, 0 },
		{ J, w, -h, 0, 0 }, { K, 0, 0, -w, h }, { L, 0, 0, 0, h }, { M, 0, 0, w, h },
	};

	if (seg) {
		v.glow(cx, cy, 3.6f, 255, 20, 60, 0.9f);
	}
	const struct { ImU32 color; float width; } passes[] = {
		{ IM_COL32(255, 10, 60, 60), 1.0f }, { IM_COL32(255, 30, 80, 150), 0.6f }, { IM_COL32(255, 150, 175, 255), 0.27f },
	};
	for (auto &pass : passes) {
		for (auto &s : shape) {
			if (!(seg & s.bit)) {
				continue;
			}
			/* Small gaps between the bars */
			float dx = s.x2 - s.x1, dy = s.y2 - s.y1, k = 0.12f / std::sqrt(dx * dx + dy * dy);
			v.line(cx + s.x1 + dx * k, cy + s.y1 + dy * k, cx + s.x2 - dx * k, cy + s.y2 - dy * k, pass.color, pass.width);
		}
		if (seg & DP) {
			v.circle(cx, cy + h, pass.width * 0.7f, pass.color);
		}
	}
}

static void draw_button(const View &v, float x, float y, bool pressed, bool hovered, bool latched)
{
	const ImU32 metal = IM_COL32(188, 190, 190, 255);

	for (float dy : { -2.25f, 2.25f }) {
		v.box(x, y + dy, 8.6f, 0.75f, metal, 0.15f);
	}
	v.box(x + 0.2f, y + 0.3f, 6.3f, 6.3f, IM_COL32(0, 0, 0, 90), 0.3f);
	v.box(x, y, 6.2f, 6.2f, IM_COL32(38, 38, 38, 255), 0.3f);
	v.box(x, y, 5.8f, 5.8f, hovered ? IM_COL32(222, 224, 222, 255) : IM_COL32(200, 202, 200, 255), 0.3f);
	for (float dx : { -2.2f, 2.2f }) {
		for (float dy : { -2.2f, 2.2f }) {
			v.circle(x + dx, y + dy, 0.45f, IM_COL32(44, 44, 44, 255));
		}
	}
	v.circle(x, y, 1.95f, IM_COL32(70, 30, 28, 255));
	if (!pressed) {
		v.circle(x + 0.12f, y + 0.2f, 1.8f, IM_COL32(110, 24, 24, 255));
	}
	v.circle(x, y, pressed ? 1.62f : 1.75f, pressed ? IM_COL32(136, 30, 30, 255) : IM_COL32(184, 48, 46, 255));
	if (latched) {
		v.draw->AddCircle(v.at(x, y), 2.4f * v.scale, IM_COL32(240, 150, 40, 255), 0, 0.35f * v.scale);
	}
}

void App::device_window()
{
	const float margin = 4;
	float board_w = pcb::kRight - pcb::kLeft, board_h = pcb::kBottom - pcb::kTop;
	ImVec2 avail = ImGui::GetContentRegionAvail(), pos = ImGui::GetCursorScreenPos();
	float footer = ImGui::GetTextLineHeightWithSpacing();

	View v;
	v.draw = ImGui::GetWindowDrawList();
	v.scale = std::max(1.0f, std::min(avail.x / (board_w + 2 * margin), (avail.y - footer) / (board_h + 2 * margin)));
	v.origin = ImVec2(pos.x + (avail.x - board_w * v.scale) / 2, pos.y + (avail.y - footer - board_h * v.scale) / 2);

	draw_pcb(v);
	for (const pcb::Part &p : pcb::parts) {
		draw_part(v, p);
	}

	const pcb::Part *button[Keyboard::kKeys] = {};
	/* SW1..SW24 in the order of the matrix, see keyboard.kicad_sch */
	static const char *const refs[Keyboard::kKeys] = {
		"SW1", "SW2", "SW3", "SW4", "SW5", "SW6", "SW7", "SW8", "SW9", "SW11", "SW13", "SW15",
		"SW10", "SW12", "SW14", "SW16", "SW17", "SW19", "SW21", "SW23", "SW18", "SW20", "SW22", "SW24",
	};
	for (const pcb::Part &p : pcb::parts) {
		for (int i = 0; i < Keyboard::kKeys; ++i) {
			if (strcmp(p.ref, refs[i]) == 0) {
				button[i] = &p;
			}
		}
	}

	/* Displays, left to right */
	float x0 = 113.03f, y0 = 59.944f;
	v.rect(x0 - 8.9f, y0 - 10.0f, x0 + 2 * 17.78f + 8.9f, y0 + 10.0f, IM_COL32(0, 0, 0, 80), 0.4f);
	for (int i = 0; i < 3; ++i) {
		float x = x0 + i * 17.78f;
		v.box(x, y0, 17.7f, 19.8f, IM_COL32(62, 16, 20, 205), 0.4f);
		v.box(x, y0, 17.7f, 11.5f, IM_COL32(36, 10, 14, 150));
		v.rect(x - 8.8f, y0 - 9.9f, x + 8.8f, y0 - 9.5f, IM_COL32(190, 90, 90, 70));
		v.line(x + 8.87f, y0 - 9.9f, x + 8.87f, y0 + 9.9f, IM_COL32(18, 4, 6, 255), 0.15f);
	}
	for (int i = 0; i < Board::kDigits; ++i) {
		float x = x0 + (i / 4) * 17.78f + (i % 4 - 1.5f) * 4.445f;
		draw_digit(v, x, y0, board_.display[i], board_.power());
	}

	/* LEDs: CHRG, HALT, heartbeat, power and battery level */
	const ImU32 clear = IM_COL32(226, 222, 200, 255);
	draw_led(v, 133.858f, 37.084f, false, clear, 255, 50, 30, board_.led_charge() ? 1 : 0);
	draw_led(v, 133.858f, 39.116f, false, clear, 255, 50, 30, leds_.halt);
	draw_led(v, 142.494f, 38.1f, false, IM_COL32(236, 200, 196, 255), 255, 40, 40, leds_.heartbeat);
	draw_led(v, 147.447f, 38.1f, true, clear, 255, 60, 20, board_.power() ? 1 : 0);
	draw_led(v, 149.987f, 38.1f, true, clear, 255, 200, 20, board_.led_battery_medium() ? 1 : 0);
	draw_led(v, 152.527f, 38.1f, true, clear, 90, 230, 30, board_.led_battery_high() ? 1 : 0);

	key_mouse_ = -1;
	for (int i = 0; i < Keyboard::kKeys; ++i) {
		if (!button[i]) {
			continue;
		}
		ImVec2 a = v.at(button[i]->x - 4.2f, button[i]->y - 3.3f), b = v.at(button[i]->x + 4.2f, button[i]->y + 3.3f);
		ImGui::PushID(i);
		ImGui::SetCursorScreenPos(a);
		ImGui::InvisibleButton(Keyboard::name(i), ImVec2(b.x - a.x, b.y - a.y));
		if (ImGui::IsItemActive()) {
			key_mouse_ = i;
		}
		if (ImGui::IsItemActivated()) {
			keys_pending_ |= 1u << i;
		}
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
			keys_latched_ ^= 1u << i;
		}
		bool latched = (keys_latched_ >> i) & 1;
		draw_button(v, button[i]->x, button[i]->y, board_.keyboard.pressed(i) || key_mouse_ == i, ImGui::IsItemHovered(), latched);
		ImGui::PopID();
	}

	const char *hint = "Click to press, right click to hold";
	ImVec2 size = ImGui::CalcTextSize(hint);
	v.draw->AddText(ImVec2(pos.x + (avail.x - size.x) / 2, pos.y + avail.y - size.y), IM_COL32(120, 124, 130, 255), hint);
}
