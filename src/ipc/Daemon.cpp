#include "Daemon.hpp"
#include "Command.hpp"
#include "Console.hpp"
#include "Privileges.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <cstring>
#include <stdexcept>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

static void	setNonblock(int fd)
{
	if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0)
		throw std::runtime_error("cannot set nonblocking fd");
}

Daemon::Daemon(const Config &config, Logger &logger, Supervisor &supervisor, bool nodaemon)
	: _config(config), _logger(logger), _supervisor(supervisor), _nodaemon(nodaemon), _listen_fd(-1), _pid_fd(-1), _attached_fd(-1)
{
}

void	Daemon::daemonize(void)
{
	pid_t	pid;
	int		fd;

	pid = fork();
	if (pid < 0)
		throw std::runtime_error("daemon fork failed");
	if (pid > 0)
		_exit(0);
	if (setsid() < 0)
		throw std::runtime_error("setsid failed");
	pid = fork();
	if (pid < 0)
		throw std::runtime_error("daemon fork failed");
	if (pid > 0)
		_exit(0);
	fd = open("/dev/null", O_RDWR);
	if (fd < 0)
		throw std::runtime_error("cannot open /dev/null");
	dup2(fd, STDIN_FILENO);
	dup2(fd, STDOUT_FILENO);
	dup2(fd, STDERR_FILENO);
	if (fd > STDERR_FILENO)
		close(fd);
}

static bool	socketInUse(const std::string &path)
{
	struct sockaddr_un	addr;
	int					fd;
	bool				in_use;

	if (path.size() >= sizeof(addr.sun_path))
		return (false);
	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return (false);
	std::memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	std::strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);
	in_use = connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) == 0;
	close(fd);
	return (in_use);
}

void	Daemon::lockPidfile(void)
{
	if (socketInUse(_config.sockfile))
		throw std::runtime_error("another taskmasterd is already listening on " + _config.sockfile);
	_pid_fd = open(_config.pidfile.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW, 0644);
	if (_pid_fd < 0)
		throw std::runtime_error("cannot open pidfile: " + _config.pidfile);
	fcntl(_pid_fd, F_SETFD, FD_CLOEXEC);
	if (flock(_pid_fd, LOCK_EX | LOCK_NB) < 0)
	{
		close(_pid_fd);
		_pid_fd = -1;
		throw std::runtime_error("another taskmasterd is already running on " + _config.pidfile);
	}
}

void	Daemon::writePidfile(void)
{
	std::string	pid;

	pid = std::to_string(getpid()) + "\n";
	if (ftruncate(_pid_fd, 0) < 0 || write(_pid_fd, pid.c_str(), pid.size()) < 0)
		throw std::runtime_error("cannot write pidfile: " + _config.pidfile);
}

void	Daemon::removeRuntimeFiles(void)
{
	unlink(_config.sockfile.c_str());
	unlink(_config.pidfile.c_str());
	if (_pid_fd >= 0)
	{
		close(_pid_fd);
		_pid_fd = -1;
	}
}

void	Daemon::openSocket(void)
{
	struct sockaddr_un	addr;

	unlink(_config.sockfile.c_str());
	_listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (_listen_fd < 0)
		throw std::runtime_error("cannot create unix socket");
	addr.sun_family = AF_UNIX;
	if (_config.sockfile.size() >= sizeof(addr.sun_path))
		throw std::runtime_error("sockfile path is too long");
	std::strncpy(addr.sun_path, _config.sockfile.c_str(), sizeof(addr.sun_path) - 1);
	addr.sun_path[sizeof(addr.sun_path) - 1] = '\0';
	if (bind(_listen_fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) < 0)
		throw std::runtime_error("cannot bind sockfile: " + _config.sockfile);
	if (listen(_listen_fd, 8) < 0)
		throw std::runtime_error("cannot listen on sockfile");
	setNonblock(_listen_fd);
	chmod(_config.sockfile.c_str(), 0660);
	if (!_config.user.empty() && geteuid() == 0)
	{
		UserIdentity	user;

		user = lookupUser(_config.user);
		if (chown(_config.sockfile.c_str(), user.uid, user.gid) < 0)
			throw std::runtime_error("cannot chown sockfile: " + _config.sockfile);
		if (chown(_config.pidfile.c_str(), user.uid, user.gid) < 0)
			throw std::runtime_error("cannot chown pidfile: " + _config.pidfile);
	}
}

void	Daemon::reply(int fd, const std::string &text)
{
	std::string	payload;

	payload = text;
	if (payload.empty() || payload[payload.size() - 1] != '\n')
		payload.push_back('\n');
	payload += "<<END>>\n";
	write(fd, payload.c_str(), payload.size());
}

void	Daemon::acceptClient(void)
{
	int			fd;
	ClientConn	client;

	fd = accept(_listen_fd, nullptr, nullptr);
	if (fd < 0)
		return ;
	setNonblock(fd);
	client.fd = fd;
	_clients.push_back(client);
}

void	Daemon::beginAttach(std::size_t index)
{
	_attached_fd = _clients[index].fd;
	write(_attached_fd, ATTACH_MARKER, std::strlen(ATTACH_MARKER));
	if (!_clients[index].buffer.empty())
	{
		_supervisor.writeAttachInput(_clients[index].buffer.data(), _clients[index].buffer.size());
		_clients[index].buffer.clear();
	}
	flushAttach();
}

void	Daemon::flushAttach(void)
{
	std::string	output;

	if (_attached_fd < 0)
		return ;
	output = _supervisor.takeAttachOutput();
	if (!output.empty())
		write(_attached_fd, output.data(), output.size());
	if (_supervisor.isAttached())
		return ;
	for (std::size_t i = 0; i < _clients.size(); ++i)
	{
		if (_clients[i].fd == _attached_fd)
		{
			closeClient(i);
			return ;
		}
	}
}

void	Daemon::closeClient(std::size_t index)
{
	if (_clients[index].fd == _attached_fd)
	{
		_supervisor.detach();
		_attached_fd = -1;
	}
	close(_clients[index].fd);
	_clients.erase(_clients.begin() + static_cast<std::ptrdiff_t>(index));
}

void	Daemon::readClient(std::size_t index)
{
	char		buf[512];
	ssize_t		nread;
	std::size_t	pos;

	nread = read(_clients[index].fd, buf, sizeof(buf));
	if (nread <= 0)
	{
		closeClient(index);
		return ;
	}
	if (_clients[index].fd == _attached_fd)
	{
		_supervisor.writeAttachInput(buf, static_cast<std::size_t>(nread));
		return ;
	}
	_clients[index].buffer.append(buf, static_cast<std::size_t>(nread));
	while ((pos = _clients[index].buffer.find('\n')) != std::string::npos)
	{
		std::string	line;
		std::string	reply_text;

		line = _clients[index].buffer.substr(0, pos);
		_clients[index].buffer.erase(0, pos + 1);
		reply_text = executeCommand(_supervisor, line);
		if (_attached_fd < 0 && _supervisor.isAttached())
		{
			beginAttach(index);
			return ;
		}
		reply(_clients[index].fd, reply_text);
		if (!_supervisor.isRunning())
			return ;
	}
}

void	Daemon::run(void)
{
	lockPidfile();
	if (!_nodaemon)
		daemonize();
	try
	{
		writePidfile();
		openSocket();
	}
	catch (const std::exception &e)
	{
		_logger.error(e.what());
		removeRuntimeFiles();
		throw ;
	}
	signal(SIGPIPE, SIG_IGN);
	_logger.info("taskmasterd started");
	try
	{
		_supervisor.prepare();
	}
	catch (const std::exception &e)
	{
		_logger.error(e.what());
		removeRuntimeFiles();
		throw ;
	}
	while (_supervisor.isRunning())
	{
		std::vector<struct pollfd>	pfds;
		struct pollfd				pfd;
		int							ready;

		pfd.fd = _supervisor.signalFd();
		pfd.events = POLLIN;
		pfd.revents = 0;
		pfds.push_back(pfd);
		pfd.fd = _listen_fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		pfds.push_back(pfd);
		for (std::size_t i = 0; i < _clients.size(); ++i)
		{
			pfd.fd = _clients[i].fd;
			pfd.events = POLLIN;
			pfd.revents = 0;
			pfds.push_back(pfd);
		}
		std::vector<int>	ptys;
		std::size_t			clients_end;

		clients_end = pfds.size();
		ptys = _supervisor.ptyFds();
		for (std::size_t i = 0; i < ptys.size(); ++i)
		{
			pfd.fd = ptys[i];
			pfd.events = POLLIN;
			pfd.revents = 0;
			pfds.push_back(pfd);
		}
		ready = poll(pfds.data(), pfds.size(), 200);
		if (ready > 0 && (pfds[0].revents & POLLIN))
			_supervisor.drainSignals();
		if (ready > 0 && (pfds[1].revents & POLLIN))
			acceptClient();
		for (std::size_t i = 0; i < _clients.size();)
		{
			std::size_t	pfd_index;

			pfd_index = i + 2;
			if (pfd_index < clients_end
				&& (pfds[pfd_index].revents & (POLLIN | POLLHUP | POLLERR)))
			{
				readClient(i);
				if (i < _clients.size() && _clients[i].fd == pfds[pfd_index].fd)
					++i;
			}
			else
				++i;
		}
		_supervisor.tick();
		flushAttach();
	}
	for (std::size_t i = 0; i < _clients.size(); ++i)
		close(_clients[i].fd);
	_clients.clear();
	if (_listen_fd >= 0)
		close(_listen_fd);
	_supervisor.finish();
	removeRuntimeFiles();
}
