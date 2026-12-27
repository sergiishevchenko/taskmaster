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
		void	reloadConfig(void);
		void	requestShutdown(void);
		bool	isRunning(void) const;

	private:
		Config					_config;
		Logger					&_logger;
		std::string				_config_path;
		std::vector<Process>	_processes;
		std::vector<ProgramConfig>	_pending_adds;
		std::vector<bool>		_pending_starts;
		int						_signal_pipe[2];
		bool					_running;
		void					setupSignals(void);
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
};

#endif
