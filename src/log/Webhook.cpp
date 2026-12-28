#include "Webhook.hpp"

#include <csignal>
#include <cstring>
#include <netdb.h>
#include <sstream>
#include <sys/socket.h>
#include <unistd.h>

static std::string	jsonEscape(const std::string &value)
{
	std::string	out;

	for (std::size_t i = 0; i < value.size(); ++i)
	{
		unsigned char	c;

		c = static_cast<unsigned char>(value[i]);
		if (c == '"' || c == '\\')
			out.push_back('\\');
		if (c >= 0x20)
			out.push_back(static_cast<char>(c));
	}
	return (out);
}

static int	connectTo(const std::string &host, const std::string &port)
{
	struct addrinfo	hints;
	struct addrinfo	*result;
	int				fd;

	std::memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(host.c_str(), port.c_str(), &hints, &result) != 0)
		return (-1);
	fd = -1;
	for (struct addrinfo *it = result; it; it = it->ai_next)
	{
		fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
		if (fd < 0)
			continue ;
		if (connect(fd, it->ai_addr, it->ai_addrlen) == 0)
			break ;
		close(fd);
		fd = -1;
	}
	freeaddrinfo(result);
	return (fd);
}

static void	postWebhook(const std::string &url, const std::string &body)
{
	std::string			rest;
	std::string			authority;
	std::string			path;
	std::string			host;
	std::string			port;
	std::string			request;
	std::size_t			slash;
	std::size_t			colon;
	std::ostringstream	out;
	char				reply[512];
	int					fd;

	rest = url.substr(7);
	slash = rest.find('/');
	authority = rest.substr(0, slash);
	path = slash == std::string::npos ? "/" : rest.substr(slash);
	colon = authority.rfind(':');
	host = authority.substr(0, colon);
	port = colon == std::string::npos ? "80" : authority.substr(colon + 1);
	fd = connectTo(host, port);
	if (fd < 0)
		_exit(1);
	out << "POST " << path << " HTTP/1.0\r\n"
		<< "Host: " << authority << "\r\n"
		<< "User-Agent: taskmaster\r\n"
		<< "Content-Type: application/json\r\n"
		<< "Content-Length: " << body.size() << "\r\n"
		<< "Connection: close\r\n\r\n"
		<< body;
	request = out.str();
	if (send(fd, request.data(), request.size(), 0) < 0)
		_exit(1);
	if (recv(fd, reply, sizeof(reply), 0) < 0)
		_exit(1);
	close(fd);
	_exit(0);
}

bool	sendWebhook(const std::string &url, const std::string &event,
	const std::string &process, int status)
{
	std::ostringstream	body;
	pid_t				pid;

	body << "{\"event\":\"" << jsonEscape(event)
		<< "\",\"process\":\"" << jsonEscape(process)
		<< "\",\"status\":" << status << "}";
	pid = fork();
	if (pid < 0)
		return (false);
	if (pid == 0)
	{
		signal(SIGCHLD, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		signal(SIGUSR2, SIG_DFL);
		signal(SIGALRM, SIG_DFL);
		signal(SIGPIPE, SIG_IGN);
		for (int fd = 3; fd < 256; ++fd)
			close(fd);
		alarm(5);
		postWebhook(url, body.str());
	}
	return (true);
}
