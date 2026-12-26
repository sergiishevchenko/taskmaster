#ifndef PROCESS_HPP
# define PROCESS_HPP

# include "Config.hpp"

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
};

pid_t	spawnProcess(const ProgramConfig &program);

#endif
