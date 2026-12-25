/* Pocket80 simulator - persistent settings */

#include "config.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>

#include <SDL3/SDL.h>

static const char *const action_names[] = {
	"Run / pause", "Step into", "Step over", "Step out", "Reset", "Power cycle", "Mute", "Reload ROM",
};

const char *action_name(Action action)
{
	return action_names[static_cast<int>(action)];
}

const std::string &Config::dir()
{
	static const std::string path = [] {
		/* Creates the directory: ~/.local/share/pocket80-sim/ */
		char *pref = SDL_GetPrefPath(nullptr, "pocket80-sim");
		std::string out = pref ? pref : "./";
		SDL_free(pref);
		return out;
	}();
	return path;
}

void Config::default_keys()
{
	auto set = [this](const char *name, SDL_Keycode first, SDL_Keycode second = SDLK_UNKNOWN) {
		keys[Keyboard::find(name)] = { { first, second } };
	};

	for (int i = 0; i < 10; ++i) {
		const char name[] = { static_cast<char>('0' + i), 0 };
		set(name, SDLK_0 + i, i ? SDLK_KP_1 + i - 1 : SDLK_KP_0);
	}
	for (int i = 0; i < 6; ++i) {
		const char name[] = { static_cast<char>('A' + i), 0 };
		set(name, SDLK_A + i);
	}
	set("F1", SDLK_F1);
	set("F2", SDLK_F2);
	set("F3", SDLK_F3);
	set("F4", SDLK_F4);
	set("INC", SDLK_UP, SDLK_KP_PLUS);
	set("DEC", SDLK_DOWN, SDLK_KP_MINUS);
	set("SEL", SDLK_TAB, SDLK_KP_PERIOD);
	set("GO!", SDLK_RETURN, SDLK_KP_ENTER);

	const SDL_Keycode action_keys[] = { SDLK_F5, SDLK_F11, SDLK_F10, SDLK_F12, SDLK_F8, SDLK_F7, SDLK_M, SDLK_F9 };
	for (size_t i = 0; i < actions.size(); ++i) {
		actions[i] = { { action_keys[i], SDLK_UNKNOWN } };
	}
}

static Binding parse_binding(const std::string &text)
{
	Binding b;
	size_t sep = text.find('|');
	b.key[0] = SDL_GetKeyFromName(text.substr(0, sep).c_str());
	if (sep != std::string::npos) {
		b.key[1] = SDL_GetKeyFromName(text.substr(sep + 1).c_str());
	}
	return b;
}

static std::string format_binding(const Binding &b)
{
	std::string out = SDL_GetKeyName(b.key[0]);
	out += "|";
	out += SDL_GetKeyName(b.key[1]);
	return out;
}

void Config::load()
{
	std::ifstream file(dir() + "config.ini");
	std::string line;

	while (std::getline(file, line)) {
		size_t eq = line.find('=');
		if (eq == std::string::npos) {
			continue;
		}
		std::string name = line.substr(0, eq), val = line.substr(eq + 1);
		int num = atoi(val.c_str());

		if (name.compare(0, 4, "key.") == 0) {
			int key = Keyboard::find(name.c_str() + 4);
			if (key >= 0) {
				keys[key] = parse_binding(val);
			}
		}
		else if (name.compare(0, 7, "action.") == 0) {
			for (size_t i = 0; i < actions.size(); ++i) {
				if (name.substr(7) == action_names[i]) {
					actions[i] = parse_binding(val);
				}
			}
		}
		else if (name == "recent") { recent.push_back(val); }
		else if (name == "volume") { volume = std::clamp(num, 0, 100) / 100.0f; }
		else if (name == "mute") { mute = num; }
		else if (name == "auto_reload") { auto_reload = num; }
		else if (name == "run_on_load") { run_on_load = num; }
		else if (name == "rom_protect") { rom_protect = num; }
		else if (name == "pty_usb") { pty[0] = num; }
		else if (name == "pty_expansion") { pty[1] = num; }
		else if (name == "ram_init") { ram_init = std::clamp(num, 0, 2); }
		else if (name == "ram_fill") { ram_fill = num & 0xff; }
		else if (name == "bounce_ms") { bounce_ms = std::clamp(num, 0, 50); }
		else if (name == "reset_delay") { reset_delay = num; }
		else if (name == "eeprom") { eeprom_path = val; }
	}
}

bool Config::save() const
{
	std::ofstream file(dir() + "config.ini", std::ios::trunc);

	for (int i = 0; i < Keyboard::kKeys; ++i) {
		file << "key." << Keyboard::name(i) << "=" << format_binding(keys[i]) << "\n";
	}
	for (size_t i = 0; i < actions.size(); ++i) {
		file << "action." << action_names[i] << "=" << format_binding(actions[i]) << "\n";
	}
	for (const std::string &path : recent) {
		file << "recent=" << path << "\n";
	}
	file << "volume=" << static_cast<int>(volume * 100 + 0.5f) << "\n"
		<< "mute=" << mute << "\n"
		<< "auto_reload=" << auto_reload << "\n"
		<< "run_on_load=" << run_on_load << "\n"
		<< "rom_protect=" << rom_protect << "\n"
		<< "pty_usb=" << pty[0] << "\n"
		<< "pty_expansion=" << pty[1] << "\n"
		<< "ram_init=" << ram_init << "\n"
		<< "ram_fill=" << ram_fill << "\n"
		<< "bounce_ms=" << bounce_ms << "\n"
		<< "reset_delay=" << reset_delay << "\n"
		<< "eeprom=" << eeprom_path << "\n";
	file.close();

	return !file.fail();
}

void Config::add_recent(const std::string &path)
{
	recent.erase(std::remove(recent.begin(), recent.end(), path), recent.end());
	recent.insert(recent.begin(), path);
	if (recent.size() > 8) {
		recent.resize(8);
	}
}
