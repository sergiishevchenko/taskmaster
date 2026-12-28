#ifndef DAEMON_HPP
# define DAEMON_HPP

# include "Config.hpp"
# include "Logger.hpp"
# include "Supervisor.hpp"

# include <string>
# include <vector>

struct ClientConn
{
	int			fd;
	std::string	buffer;
};

class Daemon
{
	public:
		Daemon(const Config &config, Logger &logger, Supervisor &supervisor, bool nodaemon);
		void	run(void);

	private:
		Config					_config;
		Logger					&_logger;
		Supervisor				&_supervisor;
		bool					_nodaemon;
		int						_listen_fd;
		int						_pid_fd;
		int						_attached_fd;
		std::vector<ClientConn>	_clients;
		void					daemonize(void);
		void					lockPidfile(void);
		void					writePidfile(void);
		void					removeRuntimeFiles(void);
		void					openSocket(void);
		void					acceptClient(void);
		void					readClient(std::size_t index);
		void					closeClient(std::size_t index);
		void					reply(int fd, const std::string &text);
		void					beginAttach(std::size_t index);
		void					flushAttach(void);
};

#endif
