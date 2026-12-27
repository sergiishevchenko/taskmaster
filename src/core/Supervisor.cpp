#include "Supervisor.hpp"

#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <iomanip>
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

static std::string	instanceName(const std::string &program, int index, int numprocs)
{
	std::ostringstream	name;

	if (numprocs <= 1)
		return (program);
	name << program << ":" << std::setw(2) << std::setfill('0') << index;
	return (name.str());
}

static Process	makeProcess(const ProgramConfig &program, int index)
{
	Process	process;

	process.program_name = program.name;
	process.index = index;
	process.name = instanceName(program.name, index, program.numprocs);
	process.config = program;
	process.pid = -1;
	process.alive = false;
	process.state = ProcessState::Stopped;
	process.exit_status = 0;
	process.retries = 0;
	process.stop_requested = false;
	return (process);
}

void	Supervisor::registerPrograms(void)
{
	for (std::size_t i = 0; i < _config.programs.size(); ++i)
	{
		int	count;

		count = _config.programs[i].numprocs;
		for (int n = 0; n < count; ++n)
			_processes.push_back(makeProcess(_config.programs[i], n));
	}
}

void	Supervisor::spawnProcessSlot(Process &process)
{
	try
	{
		process.pid = spawnProcess(process.config);
	}
	catch (const std::exception &e)
	{
		_logger.error(std::string("spawn failed ") + process.name + ": " + e.what());
		enterBackoff(process);
		return ;
	}
	process.alive = true;
	process.state = ProcessState::Starting;
	process.exit_status = 0;
	process.stop_requested = false;
	process.started_at = std::chrono::steady_clock::now();
	std::ostringstream	line;
	line << "started " << process.name << " pid=" << process.pid;
	_logger.info(line.str());
	if (process.config.starttime == 0)
	{
		process.state = ProcessState::Running;
		process.retries = 0;
		_logger.info("entered RUNNING " + process.name
			+ " pid=" + std::to_string(process.pid));
	}
}

void	Supervisor::startAutostart(void)
{
	registerPrograms();
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].config.autostart)
			spawnProcessSlot(_processes[i]);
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

bool	Supervisor::isExpectedExit(const Process &process) const
{
	for (std::size_t i = 0; i < process.config.exitcodes.size(); ++i)
	{
		if (process.config.exitcodes[i] == process.exit_status)
			return (true);
	}
	return (false);
}

bool	Supervisor::shouldAutorestart(const Process &process) const
{
	if (!_running || process.stop_requested)
		return (false);
	if (process.config.autorestart == AutoRestart::Always)
		return (true);
	if (process.config.autorestart == AutoRestart::Never)
		return (false);
	return (!isExpectedExit(process));
}

void	Supervisor::enterBackoff(Process &process)
{
	process.alive = false;
	process.pid = -1;
	process.state = ProcessState::Backoff;
	process.retries += 1;
	process.retry_at = std::chrono::steady_clock::now()
		+ std::chrono::seconds(process.retries);
	_logger.info("entered BACKOFF " + process.name
		+ " retry=" + std::to_string(process.retries));
}

void	Supervisor::handleExit(Process &process)
{
	std::ostringstream	line;

	line << "exited " << process.name << " pid=" << process.pid
		<< " status=" << process.exit_status;
	_logger.info(line.str());
	process.alive = false;
	if (!_running || process.stop_requested
		|| process.state == ProcessState::Stopping)
	{
		process.state = ProcessState::Stopped;
		process.pid = -1;
		_logger.info("stopped " + process.name);
		return ;
	}
	if (process.state == ProcessState::Starting)
	{
		_logger.error("unexpected death " + process.name
			+ " before starttime");
		enterBackoff(process);
		return ;
	}
	process.state = ProcessState::Exited;
	if (!isExpectedExit(process))
		_logger.error("unexpected death " + process.name
			+ " status=" + std::to_string(process.exit_status));
	if (shouldAutorestart(process))
	{
		_logger.info("restarting " + process.name);
		spawnProcessSlot(process);
	}
	else
		process.pid = -1;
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
		if (WIFEXITED(status))
			process->exit_status = WEXITSTATUS(status);
		else if (WIFSIGNALED(status))
			process->exit_status = 128 + WTERMSIG(status);
		handleExit(*process);
	}
}

void	Supervisor::updateStartStates(void)
{
	std::chrono::steady_clock::time_point	now;

	now = std::chrono::steady_clock::now();
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		Process	&process = _processes[i];
		long	elapsed;

		if (!process.alive || process.state != ProcessState::Starting)
			continue ;
		elapsed = std::chrono::duration_cast<std::chrono::seconds>(
			now - process.started_at).count();
		if (elapsed >= process.config.starttime)
		{
			process.state = ProcessState::Running;
			process.retries = 0;
			_logger.info("entered RUNNING " + process.name
				+ " pid=" + std::to_string(process.pid));
		}
	}
}

void	Supervisor::updateBackoff(void)
{
	std::chrono::steady_clock::time_point	now;

	now = std::chrono::steady_clock::now();
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		Process	&process = _processes[i];

		if (process.state != ProcessState::Backoff)
			continue ;
		if (process.retries > process.config.startretries)
		{
			process.state = ProcessState::Fatal;
			_logger.error("entered FATAL " + process.name);
			continue ;
		}
		if (now >= process.retry_at && _running)
		{
			_logger.info("retrying " + process.name);
			spawnProcessSlot(process);
		}
	}
}

void	Supervisor::signalGroup(const Process &process, int signo)
{
	if (process.pid <= 0)
		return ;
	if (kill(-process.pid, signo) < 0)
		kill(process.pid, signo);
}

void	Supervisor::beginStop(Process &process)
{
	process.stop_requested = true;
	if (!process.alive)
	{
		process.state = ProcessState::Stopped;
		process.pid = -1;
		return ;
	}
	process.state = ProcessState::Stopping;
	process.kill_at = std::chrono::steady_clock::now()
		+ std::chrono::seconds(process.config.stoptime);
	_logger.info("stopping " + process.name + " pid="
		+ std::to_string(process.pid) + " signal="
		+ std::to_string(process.config.stopsignal));
	signalGroup(process, process.config.stopsignal);
	if (process.config.stoptime == 0)
	{
		_logger.info("killing " + process.name + " with SIGKILL");
		signalGroup(process, SIGKILL);
	}
}

void	Supervisor::beginStopAll(void)
{
	for (std::size_t i = 0; i < _processes.size(); ++i)
		beginStop(_processes[i]);
}

bool	Supervisor::anyAlive(void) const
{
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].alive)
			return (true);
	}
	return (false);
}

void	Supervisor::updateStopping(void)
{
	std::chrono::steady_clock::time_point	now;

	now = std::chrono::steady_clock::now();
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		Process	&process = _processes[i];

		if (!process.alive || process.state != ProcessState::Stopping)
			continue ;
		if (now >= process.kill_at)
		{
			_logger.info("killing " + process.name + " pid="
				+ std::to_string(process.pid) + " with SIGKILL");
			signalGroup(process, SIGKILL);
			process.kill_at = now + std::chrono::seconds(1);
		}
	}
}

void	Supervisor::stopChildren(void)
{
	beginStopAll();
	while (anyAlive())
	{
		reapChildren();
		updateStopping();
		usleep(100000);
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
		updateStartStates();
		updateBackoff();
		updateStopping();
	}
	stopChildren();
	_logger.info("taskmaster stopped");
}
