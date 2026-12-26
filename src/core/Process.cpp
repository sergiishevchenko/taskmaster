#include "Process.hpp"

#include <stdexcept>
#include <unistd.h>
#include <vector>

pid_t	spawnProcess(const ProgramConfig &program)
{
	pid_t					pid;
	std::vector<char *>		argv;

	pid = fork();
	if (pid < 0)
		throw std::runtime_error("fork failed for " + program.name);
	if (pid == 0)
	{
		for (std::size_t i = 0; i < program.args.size(); ++i)
			argv.push_back(const_cast<char *>(program.args[i].c_str()));
		argv.push_back(nullptr);
		execvp(argv[0], argv.data());
		_exit(127);
	}
	return (pid);
}
