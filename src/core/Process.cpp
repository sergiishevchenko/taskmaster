#include "Process.hpp"
#include "Privileges.hpp"
#include "Pty.hpp"

#include <csignal>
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

static void	resetChildSignals(void)
{
	signal(SIGCHLD, SIG_DFL);
	signal(SIGINT, SIG_DFL);
	signal(SIGTERM, SIG_DFL);
	signal(SIGHUP, SIG_DFL);
	signal(SIGQUIT, SIG_DFL);
	signal(SIGPIPE, SIG_DFL);
	signal(SIGUSR1, SIG_DFL);
	signal(SIGUSR2, SIG_DFL);
}

static void	closeExtraFds(void)
{
	int	fd;

	fd = 3;
	while (fd < 256)
	{
		close(fd);
		++fd;
	}
}

static void	dropChildPrivileges(const ProgramConfig &program)
{
	if (program.user.empty())
		return ;
	try
	{
		switchUser(lookupUser(program.user));
	}
	catch (const std::exception &)
	{
		_exit(127);
	}
}

static void	applyChildSetup(const ProgramConfig &program, int slave)
{
	if (program.pty)
		enterPty(slave);
	else if (setpgid(0, 0) < 0)
		_exit(127);
	resetChildSignals();
	dropChildPrivileges(program);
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
	if (!program.pty)
	{
		redirectFd("", true, STDIN_FILENO);
		redirectFd(program.stdout_path, program.stdout_discard, STDOUT_FILENO);
		redirectFd(program.stderr_path, program.stderr_discard, STDERR_FILENO);
	}
	closeExtraFds();
}

static int	openOutputLog(const ProgramConfig &program)
{
	std::string	path;
	int			fd;

	path = program.stdout_path;
	if (!program.workingdir.empty() && path[0] != '/')
		path = program.workingdir + "/" + path;
	fd = open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
	if (fd < 0)
		throw std::runtime_error("cannot open output file: " + path);
	fcntl(fd, F_SETFD, FD_CLOEXEC);
	if (!program.user.empty() && geteuid() == 0)
	{
		UserIdentity	user;

		user = lookupUser(program.user);
		if (fchown(fd, user.uid, user.gid) < 0)
		{
			close(fd);
			throw std::runtime_error("cannot chown output file: " + path);
		}
	}
	return (fd);
}

pid_t	spawnProcess(const ProgramConfig &program, int &pty_fd, int &output_fd)
{
	pid_t				pid;
	std::vector<char *>	argv;
	PtyPair				pair;

	pty_fd = -1;
	output_fd = -1;
	pair.master = -1;
	pair.slave = -1;
	if (program.pty)
	{
		pair = openPty();
		pty_fd = pair.master;
		try
		{
			if (!program.user.empty() && geteuid() == 0)
			{
				UserIdentity	user;

				user = lookupUser(program.user);
				if (fchown(pair.slave, user.uid, user.gid) < 0)
					throw std::runtime_error("cannot chown pty for " + program.name);
			}
			if (!program.stdout_discard)
				output_fd = openOutputLog(program);
		}
		catch (const std::exception &)
		{
			close(pair.slave);
			close(pty_fd);
			pty_fd = -1;
			throw ;
		}
	}
	pid = fork();
	if (pid != 0 && pair.slave >= 0)
		close(pair.slave);
	if (pid < 0)
	{
		if (pty_fd >= 0)
			close(pty_fd);
		if (output_fd >= 0)
			close(output_fd);
		pty_fd = -1;
		output_fd = -1;
		throw std::runtime_error("fork failed for " + program.name);
	}
	if (pid == 0)
	{
		applyChildSetup(program, pair.slave);
		for (std::size_t i = 0; i < program.args.size(); ++i)
			argv.push_back(const_cast<char *>(program.args[i].c_str()));
		argv.push_back(nullptr);
		execvp(argv[0], argv.data());
		_exit(127);
	}
	if (!program.pty)
		setpgid(pid, pid);
	return (pid);
}
