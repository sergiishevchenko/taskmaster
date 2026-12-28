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
	Backoff,
	Stopping,
	Exited,
	Fatal
};

struct Process
{
	std::string		name;
	std::string		program_name;
	int				index;
	ProgramConfig	config;
	pid_t			pid;
	bool			alive;
	ProcessState	state;
	int				exit_status;
	int				retries;
	bool			stop_requested;
	bool			pending_remove;
	std::chrono::steady_clock::time_point	started_at;
	std::chrono::steady_clock::time_point	retry_at;
	std::chrono::steady_clock::time_point	kill_at;
	int				pty_fd;
	int				output_fd;
	std::string		scrollback;
};

pid_t	spawnProcess(const ProgramConfig &program, int &pty_fd, int &output_fd);

#endif
