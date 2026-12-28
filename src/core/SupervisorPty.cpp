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
			if (_attached_pid == process.pid)
				_attached_pid = -1;
			return ;
		}
		total += static_cast<std::size_t>(nread);
		if (process.output_fd >= 0)
			write(process.output_fd, buf, static_cast<std::size_t>(nread));
		if (_attached_pid == process.pid)
		{
			_attach_output.append(buf, static_cast<std::size_t>(nread));
			if (_attach_output.size() > SCROLLBACK_LIMIT)
				_attach_output.erase(0, _attach_output.size() - SCROLLBACK_LIMIT);
		}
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
		if (process.pty_fd >= 0)
			close(process.pty_fd);
		process.pty_fd = -1;
	}
	if (_attached_pid > 0 && _attached_pid == process.pid)
		_attached_pid = -1;
	if (process.output_fd >= 0)
	{
		close(process.output_fd);
		process.output_fd = -1;
	}
}

std::string	Supervisor::attachTarget(const std::vector<std::string> &names)
{
	std::vector<Process *>	targets;

	if (names.size() != 1)
		return ("error: attach requires one process name\n");
	if (isAttached())
		return ("error: another console is already attached\n");
	targets = selectTargets(names);
	if (targets.empty())
		return ("no such process\n");
	if (targets.size() > 1)
	{
		std::string	message;

		message = "error: attach needs one instance:";
		for (std::size_t i = 0; i < targets.size(); ++i)
			message += " " + targets[i]->name;
		return (message + "\n");
	}
	Process	&process = *targets[0];

	if (!process.config.pty)
		return (process.name + ": attach requires pty: true\n");
	if (!process.alive || process.pty_fd < 0)
		return (process.name + ": not running\n");
	drainPty(process);
	if (process.pty_fd < 0)
		return (process.name + ": not running\n");
	_attached_pid = process.pid;
	_attach_output = "[attached to " + process.name + ", Ctrl-] to detach]\r\n"
		+ process.scrollback;
	_logger.info("attached " + process.name);
	return ("");
}

bool	Supervisor::isAttached(void) const
{
	return (_attached_pid > 0);
}

std::string	Supervisor::takeAttachOutput(void)
{
	std::string	output;

	output.swap(_attach_output);
	return (output);
}

void	Supervisor::writeAttachInput(const char *data, std::size_t size)
{
	Process	*process;

	if (!isAttached())
		return ;
	process = findByPid(_attached_pid);
	if (!process || process->pty_fd < 0)
		return ;
	write(process->pty_fd, data, size);
}

void	Supervisor::detach(void)
{
	Process	*process;

	if (isAttached())
	{
		process = findByPid(_attached_pid);
		if (process)
			_logger.info("detached " + process->name);
	}
	_attached_pid = -1;
	_attach_output.clear();
}
