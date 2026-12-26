#ifndef PROCESS_HPP
# define PROCESS_HPP

# include "Config.hpp"

# include <string>
# include <sys/types.h>

struct Process
{
	std::string	name;
	pid_t		pid;
	bool		alive;
};

pid_t	spawnProcess(const ProgramConfig &program);

#endif
