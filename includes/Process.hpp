#ifndef PROCESS_HPP
# define PROCESS_HPP

# include "Config.hpp"

# include <chrono>
# include <string>
# include <sys/types.h>

enum class ProcessState
{
	Stopped,
	Starting,
	Running,
	Exited
};

struct Process
{
	std::string		name;
	pid_t			pid;
	bool			alive;
	ProcessState	state;
	int				exit_status;
	int				starttime;
	std::chrono::steady_clock::time_point	started_at;
};

pid_t	spawnProcess(const ProgramConfig &program);

#endif
