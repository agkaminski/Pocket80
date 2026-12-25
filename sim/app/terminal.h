/* Pocket80 simulator - built-in serial terminal */

#ifndef SIM_TERMINAL_H_
#define SIM_TERMINAL_H_

#include <cstdint>
#include <deque>
#include <string>

#include <SDL3/SDL_events.h>

class Terminal {
public:
	void put(uint8_t c);
	void clear();

	/* Returns true if the key was used. Bytes to send are added to out */
	bool key(const SDL_KeyboardEvent &event, std::deque<uint8_t> &out);

	/* Draw the text area, remembers if it has the keyboard focus */
	void draw(float height);
	bool focused() const { return focused_; }
	void lose_focus() { focused_ = false; }

	bool local_echo = false;
	bool send_lf = false; /* Enter sends CR LF instead of CR */
	bool hex = false;

private:
	std::deque<std::string> lines_ { "" };
	size_t column_ = 0;
	int escape_ = 0;
	std::deque<uint8_t> raw_;
	bool focused_ = false;
	bool scroll_ = false;
};

#endif
