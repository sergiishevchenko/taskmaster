#include "Supervisor.hpp"
#include "Privileges.hpp"
#include "Webhook.hpp"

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

Supervisor::Supervisor(const Config &config, Logger &logger, const std::string &config_path)
	: _config(config), _logger(logger), _config_path(config_path), _running(true),
	_attached_pid(-1)
{
	_signal_pipe[0] = -1;
	_signal_pipe[1] = -1;
	checkPrivileges(_config);
	applyLogLevel();
}

void	Supervisor::applyLogLevel(void)
{
	if (_config.loglevel == "debug")
		_logger.setLevel(LogLevel::Debug);
	else if (_config.loglevel == "warn")
		_logger.setLevel(LogLevel::Warn);
	else if (_config.loglevel == "error")
		_logger.setLevel(LogLevel::Error);
	else
		_logger.setLevel(LogLevel::Info);
}

void	Supervisor::checkPrivileges(const Config &config) const
{
	if (config.user != _config.user)
		throw std::runtime_error("global user cannot change on reload");
	uid_t	supervisor_uid;

	supervisor_uid = geteuid();
	if (!config.user.empty())
	{
		UserIdentity	user;

		user = lookupUser(config.user);
		checkUserSwitch(user);
		supervisor_uid = user.uid;
	}
	for (std::size_t i = 0; i < config.programs.size(); ++i)
	{
		const ProgramConfig	&program = config.programs[i];
		UserIdentity		user;

		if (program.user.empty())
		{
			if (supervisor_uid == 0 && config.user.empty())
				throw std::runtime_error(program.name
					+ ": running as root requires a global or per-program user");
			continue ;
		}
		user = lookupUser(program.user);
		if (supervisor_uid != 0 && supervisor_uid != user.uid)
			throw std::runtime_error(program.name + ": cannot switch to user " + program.user
				+ " while the supervisor runs as another unprivileged user");
	}
}

void	Supervisor::dropPrivileges(void)
{
	if (_config.user.empty())
		return ;
	switchUser(lookupUser(_config.user));
	_logger.info("running as user " + _config.user);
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
	sigaction(SIGHUP, &action, nullptr);
	sigaction(SIGUSR2, &action, nullptr);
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
	process.pending_remove = false;
	process.pty_fd = -1;
	process.output_fd = -1;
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
		process.scrollback.clear();
		process.pid = spawnProcess(process.config, process.pty_fd, process.output_fd);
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
	_logger.warn("entered BACKOFF " + process.name
		+ " retry=" + std::to_string(process.retries));
}

void	Supervisor::alert(const std::string &event, const Process &process)
{
	if (_config.webhook.empty())
		return ;
	if (sendWebhook(_config.webhook, event, process.name, process.exit_status))
		_logger.debug("webhook sent for " + process.name + ": " + event);
	else
		_logger.error("cannot send webhook for " + process.name);
}

void	Supervisor::handleExit(Process &process)
{
	std::ostringstream	line;

	line << "exited " << process.name << " pid=" << process.pid
		<< " status=" << process.exit_status;
	_logger.info(line.str());
	process.alive = false;
	closePty(process);
	if (process.pid > 0 && kill(-process.pid, SIGKILL) == 0)
		_logger.warn("killed leftover processes of " + process.name);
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
	{
		_logger.error("unexpected death " + process.name
			+ " status=" + std::to_string(process.exit_status));
		alert("unexpected_death", process);
	}
	if (shouldAutorestart(process))
	{
		_logger.info("restarting " + process.name);
		if (std::chrono::steady_clock::now() - process.started_at < std::chrono::seconds(1))
		{
			process.alive = false;
			process.pid = -1;
			process.retries = 0;
			process.state = ProcessState::Backoff;
			process.retry_at = std::chrono::steady_clock::now() + std::chrono::seconds(1);
		}
		else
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
			alert("fatal", process);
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
	_logger.debug("signal " + std::to_string(signo) + " sent to " + process.name
		+ " pid=" + std::to_string(process.pid));
	if (kill(-process.pid, signo) < 0)
		kill(process.pid, signo);
}

void	Supervisor::beginStop(Process &process)
{
	if (process.alive && process.state == ProcessState::Stopping)
		return ;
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
			_logger.warn("killing " + process.name + " pid="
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
	_logger.debug("received signal " + std::to_string(signo));
	if (signo == SIGCHLD)
		reapChildren();
	else if (signo == SIGHUP)
		reloadConfig();
	else if (signo == SIGTERM)
		requestShutdown();
	else if (signo == SIGUSR2)
	{
		if (_logger.reopen())
			_logger.info("log file reopened");
		else
			_logger.error("cannot reopen log file");
	}
}

int	Supervisor::signalFd(void) const
{
	return (_signal_pipe[0]);
}

void	Supervisor::drainSignals(void)
{
	unsigned char	byte;

	while (read(_signal_pipe[0], &byte, 1) > 0)
		handleSignal(byte);
}

void	Supervisor::prepare(void)
{
	dropPrivileges();
	setupSignals();
	signal(SIGINT, SIG_IGN);
	startAutostart();
}

void	Supervisor::tick(void)
{
	drainPtys();
	reapChildren();
	updateStartStates();
	updateBackoff();
	updateStopping();
	cleanupRemoved();
	applyPendingAdds();
}

void	Supervisor::finish(void)
{
	stopChildren();
	_logger.info("taskmaster stopped");
}

const ProgramConfig	*Supervisor::findProgram(const Config &config, const std::string &name) const
{
	for (std::size_t i = 0; i < config.programs.size(); ++i)
	{
		if (config.programs[i].name == name)
			return (&config.programs[i]);
	}
	return (nullptr);
}

bool	Supervisor::spawnChanged(const ProgramConfig &old_program, const ProgramConfig &new_program) const
{
	if (old_program.cmd != new_program.cmd)
		return (true);
	if (old_program.numprocs != new_program.numprocs)
		return (true);
	if (old_program.env != new_program.env)
		return (true);
	if (old_program.workingdir != new_program.workingdir)
		return (true);
	if (old_program.user != new_program.user)
		return (true);
	if (old_program.pty != new_program.pty)
		return (true);
	if (old_program.has_umask != new_program.has_umask)
		return (true);
	if (old_program.has_umask && old_program.umask_value != new_program.umask_value)
		return (true);
	if (old_program.stdout_discard != new_program.stdout_discard)
		return (true);
	if (old_program.stderr_discard != new_program.stderr_discard)
		return (true);
	if (old_program.stdout_path != new_program.stdout_path)
		return (true);
	if (old_program.stderr_path != new_program.stderr_path)
		return (true);
	return (false);
}

bool	Supervisor::programExists(const std::string &name) const
{
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].program_name == name)
			return (true);
	}
	return (false);
}

bool	Supervisor::programActive(const std::string &name) const
{
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].program_name != name)
			continue ;
		if (_processes[i].alive || _processes[i].state == ProcessState::Backoff
			|| _processes[i].state == ProcessState::Starting
			|| _processes[i].state == ProcessState::Running)
			return (true);
	}
	return (false);
}

void	Supervisor::removeProgram(const std::string &name)
{
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].program_name != name)
			continue ;
		_processes[i].pending_remove = true;
		beginStop(_processes[i]);
	}
}

void	Supervisor::updateProgramConfig(const std::string &name, const ProgramConfig &program)
{
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].program_name == name)
			_processes[i].config = program;
	}
}

void	Supervisor::queueProgramAdd(const ProgramConfig &program, bool start)
{
	_pending_adds.push_back(program);
	_pending_starts.push_back(start);
}

void	Supervisor::cleanupRemoved(void)
{
	std::vector<Process>	kept;

	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		if (_processes[i].pending_remove && !_processes[i].alive)
			continue ;
		kept.push_back(_processes[i]);
	}
	_processes.swap(kept);
}

void	Supervisor::applyPendingAdds(void)
{
	std::vector<ProgramConfig>	adds;
	std::vector<bool>			starts;

	adds.swap(_pending_adds);
	starts.swap(_pending_starts);
	for (std::size_t i = 0; i < adds.size(); ++i)
	{
		int	count;

		if (programExists(adds[i].name))
		{
			_pending_adds.push_back(adds[i]);
			_pending_starts.push_back(starts[i]);
			continue ;
		}
		count = adds[i].numprocs;
		for (int n = 0; n < count; ++n)
		{
			_processes.push_back(makeProcess(adds[i], n));
			if (starts[i])
				spawnProcessSlot(_processes.back());
		}
	}
}

void	Supervisor::applyReload(const Config &next)
{
	std::vector<ProgramConfig>	previous_adds;
	std::vector<bool>			previous_starts;

	previous_adds.swap(_pending_adds);
	previous_starts.swap(_pending_starts);
	for (std::size_t i = 0; i < _config.programs.size(); ++i)
	{
		const ProgramConfig	*updated;
		bool				was_active;
		std::size_t			pending;

		updated = findProgram(next, _config.programs[i].name);
		if (!updated)
		{
			_logger.info("reload removed " + _config.programs[i].name);
			removeProgram(_config.programs[i].name);
			continue ;
		}
		pending = 0;
		while (pending < previous_adds.size() && previous_adds[pending].name != updated->name)
			++pending;
		if (pending < previous_adds.size())
		{
			was_active = previous_starts[pending];
			queueProgramAdd(*updated, updated->autostart || was_active);
			continue ;
		}
		if (spawnChanged(_config.programs[i], *updated))
		{
			was_active = programActive(_config.programs[i].name);
			_logger.info("reload restarted " + _config.programs[i].name);
			removeProgram(_config.programs[i].name);
			queueProgramAdd(*updated, updated->autostart || was_active);
			continue ;
		}
		updateProgramConfig(_config.programs[i].name, *updated);
	}
	for (std::size_t i = 0; i < next.programs.size(); ++i)
	{
		if (!findProgram(_config, next.programs[i].name))
		{
			_logger.info("reload added " + next.programs[i].name);
			queueProgramAdd(next.programs[i], next.programs[i].autostart);
		}
	}
	_config = next;
	applyLogLevel();
	cleanupRemoved();
	applyPendingAdds();
}

bool	Supervisor::isRunning(void) const
{
	return (_running);
}

void	Supervisor::logCommand(const std::string &line)
{
	_logger.debug("command " + line);
}

void	Supervisor::requestShutdown(void)
{
	if (_running)
		_logger.info("shutdown requested");
	_running = false;
}

bool	Supervisor::reloadConfig(void)
{
	Config	next;

	try
	{
		next = loadConfig(_config_path);
		checkPrivileges(next);
	}
	catch (const std::exception &e)
	{
		_logger.error(std::string("reload failed: ") + e.what());
		return (false);
	}
	_logger.info("configuration reloaded from " + _config_path);
	applyReload(next);
	return (true);
}

const char	*Supervisor::stateName(ProcessState state)
{
	if (state == ProcessState::Stopped)
		return ("STOPPED");
	if (state == ProcessState::Starting)
		return ("STARTING");
	if (state == ProcessState::Running)
		return ("RUNNING");
	if (state == ProcessState::Backoff)
		return ("BACKOFF");
	if (state == ProcessState::Stopping)
		return ("STOPPING");
	if (state == ProcessState::Exited)
		return ("EXITED");
	if (state == ProcessState::Fatal)
		return ("FATAL");
	return ("UNKNOWN");
}

bool	Supervisor::matchesTarget(const Process &process, const std::string &name) const
{
	if (name == "all")
		return (true);
	if (process.name == name || process.program_name == name)
		return (true);
	return (false);
}

std::vector<Process *>	Supervisor::selectTargets(const std::vector<std::string> &names)
{
	std::vector<Process *>	selected;

	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		bool	match;

		match = names.empty();
		for (std::size_t n = 0; n < names.size(); ++n)
		{
			if (matchesTarget(_processes[i], names[n]))
				match = true;
		}
		if (match)
			selected.push_back(&_processes[i]);
	}
	return (selected);
}

std::string	Supervisor::statusText(const std::vector<std::string> &names) const
{
	std::ostringstream	out;
	bool				found;

	found = false;
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		const Process	&process = _processes[i];
		bool			match;

		match = names.empty();
		for (std::size_t n = 0; n < names.size(); ++n)
		{
			if (matchesTarget(process, names[n]))
				match = true;
		}
		if (!match)
			continue ;
		found = true;
		out << std::left << std::setw(32) << process.name
			<< std::setw(10) << stateName(process.state);
		if (process.alive)
		{
			long	uptime;
			long	hours;
			long	minutes;
			long	seconds;

			uptime = std::chrono::duration_cast<std::chrono::seconds>(
				std::chrono::steady_clock::now() - process.started_at).count();
			hours = uptime / 3600;
			minutes = (uptime % 3600) / 60;
			seconds = uptime % 60;
			out << "pid " << process.pid << ", uptime "
				<< hours << ":" << std::right << std::setw(2) << std::setfill('0') << minutes
				<< ":" << std::setw(2) << seconds << std::setfill(' ');
		}
		out << "\n";
	}
	if (!found)
		return ("no such process\n");
	return (out.str());
}

std::string	Supervisor::startTargets(const std::vector<std::string> &names)
{
	std::vector<Process *>	targets;
	std::ostringstream		out;

	if (names.empty())
		return ("error: start requires a process name\n");
	targets = selectTargets(names);
	if (targets.empty())
		return ("no such process\n");
	for (std::size_t i = 0; i < targets.size(); ++i)
	{
		Process	&process = *targets[i];

		if (process.alive || process.state == ProcessState::Backoff
			|| process.state == ProcessState::Starting
			|| process.state == ProcessState::Running)
		{
			out << process.name << ": already started\n";
			continue ;
		}
		process.retries = 0;
		process.stop_requested = false;
		spawnProcessSlot(process);
		out << process.name << ": started\n";
	}
	return (out.str());
}

void	Supervisor::waitUntilStopped(const std::vector<pid_t> &pids)
{
	while (true)
	{
		bool	any_alive;

		reapChildren();
		updateStopping();
		any_alive = false;
		for (std::size_t i = 0; i < _processes.size(); ++i)
		{
			for (std::size_t n = 0; n < pids.size(); ++n)
			{
				if (_processes[i].pid == pids[n] && _processes[i].alive)
					any_alive = true;
			}
		}
		if (!any_alive)
			return ;
		usleep(100000);
	}
}

std::string	Supervisor::stopTargets(const std::vector<std::string> &names)
{
	std::vector<Process *>	targets;
	std::vector<pid_t>		pids;
	std::ostringstream		out;

	if (names.empty())
		return ("error: stop requires a process name\n");
	targets = selectTargets(names);
	if (targets.empty())
		return ("no such process\n");
	for (std::size_t i = 0; i < targets.size(); ++i)
	{
		Process	&process = *targets[i];

		if (!process.alive && process.state != ProcessState::Backoff)
		{
			out << process.name << ": not running\n";
			continue ;
		}
		if (process.alive)
			pids.push_back(process.pid);
		beginStop(process);
		out << process.name << ": stopped\n";
	}
	waitUntilStopped(pids);
	return (out.str());
}

std::string	Supervisor::restartTargets(const std::vector<std::string> &names)
{
	std::string	stopped;
	std::string	started;

	if (names.empty())
		return ("error: restart requires a process name\n");
	stopped = stopTargets(names);
	started = startTargets(names);
	return (stopped + started);
}

std::vector<std::string>	Supervisor::targetNames(void) const
{
	std::vector<std::string>	names;

	names.push_back("all");
	for (std::size_t i = 0; i < _processes.size(); ++i)
	{
		names.push_back(_processes[i].name);
		if (_processes[i].program_name != _processes[i].name)
			names.push_back(_processes[i].program_name);
	}
	return (names);
}
