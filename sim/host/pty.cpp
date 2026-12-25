/* Pocket80 simulator - pseudo terminal connected to a serial port */

#include "pty.h"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include <fcntl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

bool Pty::open(const std::string &link, std::string &error)
{
	close();

	master_ = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
	char name[128];
	if (master_ < 0 || grantpt(master_) != 0 || unlockpt(master_) != 0 ||
			ptsname_r(master_, name, sizeof(name)) != 0) {
		error = std::string("Cannot create a pseudo terminal: ") + strerror(errno);
		close();
		return false;
	}
	name_ = name;

	/* Keep the other side open, so the terminal survives reconnections */
	slave_ = ::open(name, O_RDWR | O_NOCTTY | O_CLOEXEC);
	struct termios tio;
	if (slave_ < 0 || tcgetattr(slave_, &tio) != 0) {
		error = "Cannot open " + name_ + ": " + strerror(errno);
		close();
		return false;
	}
	cfmakeraw(&tio);
	tcsetattr(slave_, TCSANOW, &tio);

	if (!link.empty()) {
		/* Replace only our own stale links, never a regular file */
		struct stat st;
		if (lstat(link.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) {
			unlink(link.c_str());
		}
		if (symlink(name, link.c_str()) == 0) {
			link_ = link;
		}
	}

	return true;
}

void Pty::close()
{
	if (!link_.empty()) {
		/* Another instance could have taken the link over */
		char target[128];
		ssize_t len = readlink(link_.c_str(), target, sizeof(target));
		if (len > 0 && name_ == std::string(target, len)) {
			unlink(link_.c_str());
		}
	}
	if (slave_ >= 0) {
		::close(slave_);
	}
	if (master_ >= 0) {
		::close(master_);
	}
	master_ = slave_ = -1;
	name_.clear();
	link_.clear();
}

void Pty::write(const uint8_t *data, size_t len)
{
	/* Data is lost if nobody reads it, as on a real line */
	while (is_open() && len > 0) {
		ssize_t n = ::write(master_, data, len);
		if (n <= 0) {
			break;
		}
		data += n;
		len -= n;
	}
}

void Pty::read(std::deque<uint8_t> &out)
{
	uint8_t buff[256];

	/* Leave the rest in the kernel, it throttles the sender */
	while (is_open() && out.size() < 256) {
		ssize_t n = ::read(master_, buff, sizeof(buff));
		if (n <= 0) {
			break;
		}
		out.insert(out.end(), buff, buff + n);
	}
}
