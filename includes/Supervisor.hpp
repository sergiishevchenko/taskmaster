#ifndef SUPERVISOR_HPP
# define SUPERVISOR_HPP

# include "Config.hpp"
# include "Logger.hpp"
# include "Process.hpp"

# include <string>
# include <vector>

class Supervisor
{
	public:
		Supervisor(const Config &config, Logger &logger, const std::string &config_path);
		void	startAutostart(void);
		void	run(void);
		void	prepare(void);
		void	tick(void);
		void	finish(void);
		void	drainSignals(void);
		int		signalFd(void) const;
		bool	reloadConfig(void);
		void	requestShutdown(void);
		void	logCommand(const std::string &line);
		bool	isRunning(void) const;
		std::string	statusText(const std::vector<std::string> &names) const;
		std::string	startTargets(const std::vector<std::string> &names);
		std::string	stopTargets(const std::vector<std::string> &names);
		std::string	restartTargets(const std::vector<std::string> &names);
		std::vector<std::string>	targetNames(void) const;
		std::vector<int>	ptyFds(void) const;
		void	drainPtys(void);
		std::string	attachTarget(const std::vector<std::string> &names);
		bool	isAttached(void) const;
		std::string	takeAttachOutput(void);
		void	writeAttachInput(const char *data, std::size_t size);
		void	detach(void);

	private:
		Config					_config;
		Logger					&_logger;
		std::string				_config_path;
		std::vector<Process>	_processes;
		std::vector<ProgramConfig>	_pending_adds;
		std::vector<bool>		_pending_starts;
		int						_signal_pipe[2];
		bool					_running;
		pid_t					_attached_pid;
		std::string				_attach_output;
		void					setupSignals(void);
		void					checkPrivileges(const Config &config) const;
		void					dropPrivileges(void);
		void					applyLogLevel(void);
		void					alert(const std::string &event, const Process &process);
		void					drainPty(Process &process);
		void					closePty(Process &process);
		void					registerPrograms(void);
		void					spawnProcessSlot(Process &process);
		void					reapChildren(void);
		void					handleExit(Process &process);
		void					updateStartStates(void);
		void					updateBackoff(void);
		void					updateStopping(void);
		void					beginStop(Process &process);
		void					beginStopAll(void);
		bool					anyAlive(void) const;
		void					handleSignal(int signo);
		void					stopChildren(void);
		void					signalGroup(const Process &process, int signo);
		Process					*findByPid(pid_t pid);
		bool					isExpectedExit(const Process &process) const;
		bool					shouldAutorestart(const Process &process) const;
		void					enterBackoff(Process &process);
		void					applyReload(const Config &next);
		void					removeProgram(const std::string &name);
		void					updateProgramConfig(const std::string &name, const ProgramConfig &program);
		void					queueProgramAdd(const ProgramConfig &program, bool start);
		void					applyPendingAdds(void);
		void					cleanupRemoved(void);
		bool					programExists(const std::string &name) const;
		bool					programActive(const std::string &name) const;
		const ProgramConfig		*findProgram(const Config &config, const std::string &name) const;
		bool					spawnChanged(const ProgramConfig &old_program, const ProgramConfig &new_program) const;
		bool					matchesTarget(const Process &process, const std::string &name) const;
		std::vector<Process *>	selectTargets(const std::vector<std::string> &names);
		void					waitUntilStopped(const std::vector<pid_t> &pids);
		static const char		*stateName(ProcessState state);
};

#endif
