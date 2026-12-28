#include "Client.hpp"
#include "Console.hpp"
#include <poll.h>

#include <cstring>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

Client::Client(const std::string &sockfile)
	: _sockfile(sockfile), _fd(-1)
{
	connectSocket();
}

Client::~Client(void)
{
	if (_fd >= 0)
		close(_fd);
}

void	Client::connectSocket(void)
{
	struct sockaddr_un	addr;
	int					attempt;

	if (_sockfile.size() >= sizeof(addr.sun_path))
		throw std::runtime_error("sockfile path is too long");
	for (attempt = 0; attempt < 20; ++attempt)
	{
		_fd = socket(AF_UNIX, SOCK_STREAM, 0);
		if (_fd < 0)
			throw std::runtime_error("cannot create unix socket");
		std::memset(&addr, 0, sizeof(addr));
		addr.sun_family = AF_UNIX;
		std::strncpy(addr.sun_path, _sockfile.c_str(), sizeof(addr.sun_path) - 1);
		if (connect(_fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) == 0)
			return ;
		close(_fd);
		_fd = -1;
		usleep(100000);
	}
	throw std::runtime_error("cannot connect to sockfile: " + _sockfile);
}

void	Client::writeLine(const std::string &line)
{
	std::string	payload;
	std::size_t	sent;
	ssize_t		nwritten;

	payload = line;
	if (payload.empty() || payload[payload.size() - 1] != '\n')
		payload.push_back('\n');
	sent = 0;
	while (sent < payload.size())
	{
		nwritten = write(_fd, payload.c_str() + sent, payload.size() - sent);
		if (nwritten < 0)
			throw std::runtime_error("cannot write to taskmasterd");
		sent += static_cast<std::size_t>(nwritten);
	}
}

std::string	Client::readReply(std::string buffer)
{
	char		chunk[512];
	ssize_t		nread;
	std::size_t	end_pos;
	const std::string	marker = "<<END>>\n";

	end_pos = buffer.find(marker);
	if (end_pos != std::string::npos)
		return (buffer.substr(0, end_pos));
	while (true)
	{
		nread = read(_fd, chunk, sizeof(chunk));
		if (nread < 0)
			throw std::runtime_error("cannot read from taskmasterd");
		if (nread == 0)
			throw std::runtime_error("taskmasterd closed the connection");
		buffer.append(chunk, static_cast<std::size_t>(nread));
		end_pos = buffer.find(marker);
		if (end_pos != std::string::npos)
			return (buffer.substr(0, end_pos));
	}
}

std::string	Client::request(const std::string &line)
{
	writeLine(line);
	return (readReply(""));
}

void	Client::bridgeConsole(const std::string &initial)
{
	RawConsole		console;
	struct pollfd	pfds[2];
	char			buf[4096];
	ssize_t			nread;
	char			*detach_at;

	console.enable();
	writeAll(STDOUT_FILENO, initial.data(), initial.size());
	while (true)
	{
		pfds[0].fd = _fd;
		pfds[0].events = POLLIN;
		pfds[0].revents = 0;
		pfds[1].fd = STDIN_FILENO;
		pfds[1].events = POLLIN;
		pfds[1].revents = 0;
		if (poll(pfds, 2, -1) < 0)
			break ;
		if (pfds[0].revents & (POLLIN | POLLHUP | POLLERR))
		{
			nread = read(_fd, buf, sizeof(buf));
			if (nread <= 0)
				break ;
			writeAll(STDOUT_FILENO, buf, static_cast<std::size_t>(nread));
		}
		if (pfds[1].revents & (POLLIN | POLLHUP))
		{
			nread = read(STDIN_FILENO, buf, sizeof(buf));
			if (nread <= 0)
				break ;
			detach_at = static_cast<char *>(std::memchr(buf, DETACH_KEY, static_cast<std::size_t>(nread)));
			if (detach_at)
			{
				writeAll(_fd, buf, static_cast<std::size_t>(detach_at - buf));
				break ;
			}
			writeAll(_fd, buf, static_cast<std::size_t>(nread));
		}
	}
}

std::string	Client::attach(const std::string &line)
{
	const std::string	marker = ATTACH_MARKER;
	std::string			buffer;
	char				chunk[4096];
	ssize_t				nread;

	writeLine(line);
	while (buffer.find('\n') == std::string::npos)
	{
		nread = read(_fd, chunk, sizeof(chunk));
		if (nread <= 0)
			throw std::runtime_error("taskmasterd closed the connection");
		buffer.append(chunk, static_cast<std::size_t>(nread));
	}
	if (buffer.compare(0, marker.size(), marker) != 0)
		return (readReply(buffer));
	bridgeConsole(buffer.substr(marker.size()));
	shutdown(_fd, SHUT_WR);
	while (read(_fd, chunk, sizeof(chunk)) > 0)
		;
	close(_fd);
	_fd = -1;
	connectSocket();
	return ("\n[detached]\n");
}
