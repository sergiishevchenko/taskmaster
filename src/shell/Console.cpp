#include "Console.hpp"

#include <cerrno>
#include <sstream>
#include <unistd.h>

RawConsole::RawConsole(void)
	: _saved(), _active(false)
{
}

RawConsole::~RawConsole(void)
{
	restore();
}

void	RawConsole::enable(void)
{
	struct termios	raw;

	if (_active || !isatty(STDIN_FILENO) || tcgetattr(STDIN_FILENO, &_saved) < 0)
		return ;
	raw = _saved;
	cfmakeraw(&raw);
	if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0)
		_active = true;
}

void	RawConsole::restore(void)
{
	if (!_active)
		return ;
	tcsetattr(STDIN_FILENO, TCSANOW, &_saved);
	_active = false;
}

void	writeAll(int fd, const char *data, std::size_t size)
{
	std::size_t	sent;
	ssize_t		nwritten;

	sent = 0;
	while (sent < size)
	{
		nwritten = write(fd, data + sent, size - sent);
		if (nwritten < 0 && errno == EINTR)
			continue ;
		if (nwritten <= 0)
			return ;
		sent += static_cast<std::size_t>(nwritten);
	}
}

bool	isAttachCommand(const std::string &line)
{
	std::istringstream	stream(line);
	std::string			word;

	stream >> word;
	return (word == "attach" || word == "fg");
}
