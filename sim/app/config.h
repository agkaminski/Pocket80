/* Pocket80 simulator - persistent settings */

#ifndef SIM_CONFIG_H_
#define SIM_CONFIG_H_

#include <array>
#include <string>
#include <vector>

#include <SDL3/SDL_keycode.h>

#include "keyboard.h"

enum class Action { kRun, kStepInto, kStepOver, kStepOut, kReset, kPowerCycle, kMute, kReload, kCount };

const char *action_name(Action action);

struct Binding {
	SDL_Keycode key[2] = { SDLK_UNKNOWN, SDLK_UNKNOWN };

	bool matches(SDL_Keycode k) const { return k != SDLK_UNKNOWN && (key[0] == k || key[1] == k); }
};

struct Config {
	std::array<Binding, Keyboard::kKeys> keys;
	std::array<Binding, static_cast<size_t>(Action::kCount)> actions;

	std::vector<std::string> recent;
	float volume = 0.3f;
	bool mute = false;
	bool auto_reload = true;
	bool run_on_load = true;
	bool rom_protect = true;
	bool pty[2] = { true, true };
	int ram_init = 2; /* Board::RamInit */
	int ram_fill = 0xff;
	int bounce_ms = 0;
	bool reset_delay = true;
	std::string eeprom_path; /* empty - default file */

	Config() { default_keys(); }

	void default_keys();
	void load();
	bool save() const;
	void add_recent(const std::string &path);

	/* Directory for all persistent files, with a trailing slash */
	static const std::string &dir();
	std::string eeprom_file() const { return eeprom_path.empty() ? dir() + "eeprom.bin" : eeprom_path; }
};

#endif
