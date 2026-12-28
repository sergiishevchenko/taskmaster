#include "Supervisor.hpp"

#include <cerrno>
#include <unistd.h>

static const std::size_t	SCROLLBACK_LIMIT = 65536;

std::vector<int>	Supervisor::ptyFds(void) const
{
	std::vector<int>	fds;

	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].pty_fd >= 0)
			fds.push_back(_processes[i].pty_fd);
	}
	return (fds);
}

void	Supervisor::drainPty(Process &process)
{
	char		buf[4096];
	ssize_t		nread;
	std::size_t	total;

	total = 0;
	while (process.pty_fd >= 0 && total < SCROLLBACK_LIMIT)
	{
		nread = read(process.pty_fd, buf, sizeof(buf));
		if (nread < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
			return ;
		if (nread <= 0)
		{
			close(process.pty_fd);
			process.pty_fd = -1;
			return ;
		}
		total += static_cast<std::size_t>(nread);
		if (process.output_fd >= 0)
			write(process.output_fd, buf, static_cast<std::size_t>(nread));
		process.scrollback.append(buf, static_cast<std::size_t>(nread));
		if (process.scrollback.size() > SCROLLBACK_LIMIT)
			process.scrollback.erase(0, process.scrollback.size() - SCROLLBACK_LIMIT);
	}
}

void	Supervisor::drainPtys(void)
{
	for (std::size_t i = 0; i < _processes.size(); ++i)
		drainPty(_processes[i]);
}

void	Supervisor::closePty(Process &process)
{
	if (process.pty_fd >= 0)
	{
		drainPty(process);
		close(process.pty_fd);
		process.pty_fd = -1;
	}
	if (process.output_fd >= 0)
	{
		close(process.output_fd);
		process.output_fd = -1;
	}
}
