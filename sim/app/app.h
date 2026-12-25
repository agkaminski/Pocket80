/* Pocket80 simulator - graphical application */

#ifndef SIM_APP_H_
#define SIM_APP_H_

#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#include "imgui.h"

#include "board.h"
#include "config.h"
#include "loader.h"
#include "pty.h"
#include "terminal.h"

struct MemoryEditor;

class App {
public:
	App(SDL_Window *window, ImFont *mono);
	~App();

	/* Returns false if the application should quit */
	bool event(const SDL_Event &event);
	/* Run the simulation for the real time that passed and draw everything */
	void frame(double dt);

	bool load(const std::string &path);
	void set_running(bool run);

private:
	enum class Dialog { kRom, kSaveAll, kSaveRom, kSaveRam, kLoadEeprom, kSaveEeprom, kUartFile };

	/* app.cpp */
	void simulate(double dt);
	void update_keys();
	void update_uarts();
	void check_rom_file();
	void menu();
	void toolbar();
	void layout(unsigned dock);
	void action(Action action);
	void apply_config();
	void open_dialog(Dialog kind);
	void dialog_done(Dialog kind, const std::string &path);
	static void dialog_callback(void *arg, const char *const *files, int filter);
	void message(const std::string &text, bool error = false);
	void power_cycle();
	void save_eeprom();
	std::string symbol_or_hex(uint16_t addr) const;

	/* device_view.cpp */
	void device_window();

	/* debugger_view.cpp */
	void cpu_window();
	void disassembly_window();
	void memory_window();
	void breakpoints_window();
	void goto_address(uint16_t addr);
	uint16_t align_before(uint16_t addr, int lines);
	int disassemble_at(uint16_t addr, std::string &text);

	/* hardware_view.cpp */
	void peripherals_window();
	void expansion_window();
	void uart_window(int index);
	void log_window();
	void settings_window();
	void binding_row(const char *name, Binding &binding, int id);

	SDL_Window *window_;
	ImFont *mono_;
	Board board_;
	Config config_;
	Symbols symbols_;

	bool running_ = false;
	double speed_ = 1;       /* 0 - as fast as possible */
	double ticks_due_ = 0;
	double real_speed_ = 0, speed_time_ = 0;
	uint64_t speed_ticks_ = 0;
	Board::Leds leds_ {};

	std::string rom_path_, symbols_path_;
	SDL_PathInfo rom_info_ {}, rom_pending_ {};
	double rom_check_ = 0;
	double save_check_ = 0;
	std::string status_;
	bool status_error_ = false;

	SDL_AudioStream *audio_ = nullptr;

	/* Keyboard of the device: sources are combined in update_keys() */
	uint32_t keys_host_ = 0, keys_latched_ = 0, keys_pending_ = 0;
	int key_mouse_ = -1;
	uint64_t key_until_[Keyboard::kKeys] = {};
	SDL_Keycode *capture_ = nullptr; /* binding being changed */
	bool reset_held_ = false;

	Terminal terminal_[2];
	Pty pty_[2];
	int uart_file_ = 0;

	std::mutex dialog_mutex_;
	std::deque<std::pair<Dialog, std::string>> dialog_results_;
	struct DialogArg {
		App *app;
		Dialog kind;
	};
	bool ask_path_ = false; /* fallback if there is no system file dialog */
	Dialog ask_kind_ = Dialog::kRom;
	std::string ask_text_;

	/* Debugger state */
	uint16_t dis_top_ = 0;
	bool dis_follow_ = true;
	uint16_t dis_last_pc_ = 0xffff;
	std::string goto_text_, break_text_;
	int break_kind_ = 0;
	MemoryEditor *mem_edit_;
	int mem_space_ = 0;

	bool layout_done_ = false;
	int focus_[10] = {}; /* select the tab after that many frames */
	bool settings_open_ = false;
	bool show_[10] = { true, true, true, true, true, true, true, true, true, true };
};

#endif
