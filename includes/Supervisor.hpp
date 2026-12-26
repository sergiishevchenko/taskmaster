#ifndef SUPERVISOR_HPP
# define SUPERVISOR_HPP

# include "Config.hpp"
# include "Logger.hpp"
# include "Process.hpp"

# include <vector>

class Supervisor
{
	public:
		Supervisor(const Config &config, Logger &logger);
		void	startAutostart(void);
		void	run(void);

	private:
		Config					_config;
		Logger					&_logger;
		std::vector<Process>	_processes;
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
};

#endif
