#ifndef CONSOLE_HPP
# define CONSOLE_HPP

# include <string>
# include <termios.h>

# define DETACH_KEY 0x1d
# define ATTACH_MARKER "<<ATTACH>>\n"

class RawConsole
{
	public:
		RawConsole(void);
		~RawConsole(void);
		void	enable(void);
		void	restore(void);

	private:
		struct termios	_saved;
		bool			_active;
};

void	writeAll(int fd, const char *data, std::size_t size);
bool	isAttachCommand(const std::string &line);

#endif
