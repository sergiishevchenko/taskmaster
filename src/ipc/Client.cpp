#include "Client.hpp"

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

std::string	Client::readReply(void)
{
	std::string	buffer;
	char		chunk[512];
	ssize_t		nread;
	std::size_t	end_pos;
	const std::string	marker = "<<END>>\n";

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
	return (readReply());
}
