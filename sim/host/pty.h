/* Pocket80 simulator - pseudo terminal connected to a serial port */

#ifndef SIM_PTY_H_
#define SIM_PTY_H_

#include <cstdint>
#include <deque>
#include <string>

class Pty {
public:
	~Pty() { close(); }

	/* link - optional path of a symlink to the terminal, for a stable name */
	bool open(const std::string &link, std::string &error);
	void close();
	bool is_open() const { return master_ >= 0; }

	/* Path to be used with a terminal emulator */
	const std::string &path() const { return link_.empty() ? name_ : link_; }

	void write(const uint8_t *data, size_t len);
	void read(std::deque<uint8_t> &out);

private:
	int master_ = -1, slave_ = -1;
	std::string name_, link_;
};

#endif
