#include "Pty.hpp"

#include <cstdlib>
#include <fcntl.h>
#include <stdexcept>
#include <sys/ioctl.h>
#include <unistd.h>

PtyPair	openPty(void)
{
	PtyPair	pair;
	char	*name;

	pair.master = posix_openpt(O_RDWR | O_NOCTTY);
	if (pair.master < 0)
		throw std::runtime_error("cannot open pty");
	name = nullptr;
	if (grantpt(pair.master) == 0 && unlockpt(pair.master) == 0)
		name = ptsname(pair.master);
	pair.slave = name ? open(name, O_RDWR | O_NOCTTY) : -1;
	if (pair.slave < 0)
	{
		close(pair.master);
		throw std::runtime_error("cannot prepare pty");
	}
	fcntl(pair.master, F_SETFL, O_NONBLOCK);
	fcntl(pair.master, F_SETFD, FD_CLOEXEC);
	return (pair);
}

void	enterPty(int slave)
{
	if (setsid() < 0)
		_exit(127);
	if (ioctl(slave, TIOCSCTTY, 0) < 0)
		_exit(127);
	if (dup2(slave, STDIN_FILENO) < 0 || dup2(slave, STDOUT_FILENO) < 0
		|| dup2(slave, STDERR_FILENO) < 0)
		_exit(127);
	if (slave > STDERR_FILENO)
		close(slave);
}
