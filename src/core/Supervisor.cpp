#include "Supervisor.hpp"

#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sstream>
#include <stdexcept>
#include <unistd.h>
#include <sys/wait.h>

static int	g_signal_fd = -1;

static void	onSignal(int signo)
{
	unsigned char	byte;

	byte = static_cast<unsigned char>(signo);
	if (g_signal_fd >= 0)
		write(g_signal_fd, &byte, 1);
}

Supervisor::Supervisor(const Config &config, Logger &logger)
	: _config(config), _logger(logger), _running(true)
{
	_signal_pipe[0] = -1;
	_signal_pipe[1] = -1;
}

void	Supervisor::setupSignals(void)
{
	struct sigaction	action;

	if (pipe(_signal_pipe) < 0)
		throw std::runtime_error("cannot create signal pipe");
	fcntl(_signal_pipe[0], F_SETFL, O_NONBLOCK);
	fcntl(_signal_pipe[1], F_SETFL, O_NONBLOCK);
	g_signal_fd = _signal_pipe[1];
	action.sa_handler = onSignal;
	sigemptyset(&action.sa_mask);
	action.sa_flags = 0;
	sigaction(SIGCHLD, &action, nullptr);
	sigaction(SIGINT, &action, nullptr);
	sigaction(SIGTERM, &action, nullptr);
}

void	Supervisor::startProgram(const ProgramConfig &program)
{
	Process	process;

	process.name = program.name;
	process.pid = spawnProcess(program);
	process.alive = true;
	process.state = ProcessState::Starting;
	process.exit_status = 0;
	_processes.push_back(process);
	std::ostringstream	line;
	line << "started " << process.name << " pid=" << process.pid;
	_logger.info(line.str());
}

void	Supervisor::startAutostart(void)
{
	for (std::size_t i = 0; i < _config.programs.size(); ++i)
	{
		if (_config.programs[i].autostart)
			startProgram(_config.programs[i]);
	}
}

Process	*Supervisor::findByPid(pid_t pid)
{
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].pid == pid)
			return (&_processes[i]);
	}
	return (nullptr);
}

void	Supervisor::reapChildren(void)
{
	pid_t	pid;
	int		status;

	while ((pid = waitpid(-1, &status, WNOHANG)) > 0)
	{
		Process	*process;

		process = findByPid(pid);
		if (!process)
			continue ;
		process->alive = false;
		process->state = ProcessState::Exited;
		if (WIFEXITED(status))
			process->exit_status = WEXITSTATUS(status);
		else if (WIFSIGNALED(status))
			process->exit_status = 128 + WTERMSIG(status);
		std::ostringstream	line;
		line << "exited " << process->name << " pid=" << pid
			<< " status=" << process->exit_status;
		_logger.info(line.str());
	}
}

void	Supervisor::stopChildren(void)
{
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].alive)
			kill(_processes[i].pid, SIGTERM);
	}
	for (int i = 0; i < 20; ++i)
	{
		reapChildren();
		bool	any_alive;

		any_alive = false;
		for (std::size_t j = 0; j < _processes.size(); ++j)
		{
			if (_processes[j].alive)
				any_alive = true;
		}
		if (!any_alive)
			return ;
		usleep(100000);
	}
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].alive)
			kill(_processes[i].pid, SIGKILL);
	}
	reapChildren();
}

void	Supervisor::handleSignal(int signo)
{
	if (signo == SIGCHLD)
		reapChildren();
	else if (signo == SIGINT || signo == SIGTERM)
	{
		_logger.info("shutdown requested");
		_running = false;
	}
}

void	Supervisor::run(void)
{
	setupSignals();
	startAutostart();
	while (_running)
	{
		struct pollfd	pfd;
		int				ready;

		pfd.fd = _signal_pipe[0];
		pfd.events = POLLIN;
		pfd.revents = 0;
		ready = poll(&pfd, 1, 200);
		if (ready > 0 && (pfd.revents & POLLIN))
		{
			unsigned char	byte;

			while (read(_signal_pipe[0], &byte, 1) > 0)
				handleSignal(byte);
		}
		reapChildren();
	}
	stopChildren();
	_logger.info("taskmaster stopped");
}
