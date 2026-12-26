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
		void					startProgram(const ProgramConfig &program);
		void					reapChildren(void);
		void					updateStartStates(void);
		void					handleSignal(int signo);
		void					stopChildren(void);
		Process					*findByPid(pid_t pid);
};

#endif
