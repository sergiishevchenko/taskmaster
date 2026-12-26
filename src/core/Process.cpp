#include "Process.hpp"

#include <fcntl.h>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

static void	redirectFd(const std::string &path, bool discard, int target)
{
	int	fd;

	if (discard)
		fd = open("/dev/null", O_RDWR);
	else
		fd = open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
	if (fd < 0)
		_exit(127);
	if (dup2(fd, target) < 0)
		_exit(127);
	if (fd != target)
		close(fd);
}

static void	applyChildSetup(const ProgramConfig &program)
{
	if (!program.workingdir.empty() && chdir(program.workingdir.c_str()) < 0)
		_exit(127);
	if (program.has_umask)
		umask(program.umask_value);
	for (std::map<std::string, std::string>::const_iterator it = program.env.begin();
		it != program.env.end(); ++it)
	{
		if (setenv(it->first.c_str(), it->second.c_str(), 1) < 0)
			_exit(127);
	}
	redirectFd(program.stdout_path, program.stdout_discard, STDOUT_FILENO);
	redirectFd(program.stderr_path, program.stderr_discard, STDERR_FILENO);
}

pid_t	spawnProcess(const ProgramConfig &program)
{
	pid_t				pid;
	std::vector<char *>	argv;

	pid = fork();
	if (pid < 0)
		throw std::runtime_error("fork failed for " + program.name);
	if (pid == 0)
	{
		applyChildSetup(program);
		for (std::size_t i = 0; i < program.args.size(); ++i)
			argv.push_back(const_cast<char *>(program.args[i].c_str()));
		argv.push_back(nullptr);
		execvp(argv[0], argv.data());
		_exit(127);
	}
	return (pid);
}
