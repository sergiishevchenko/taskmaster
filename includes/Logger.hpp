#ifndef LOGGER_HPP
# define LOGGER_HPP

# include <fstream>
# include <string>

enum class LogLevel
{
	Debug,
	Info,
	Warn,
	Error
};

class Logger
{
	public:
		explicit Logger(const std::string &path);
		~Logger(void);
		void	enableSyslog(void);
		void	setLevel(LogLevel level);
		bool	reopen(void);
		void	debug(const std::string &message);
		void	info(const std::string &message);
		void	warn(const std::string &message);
		void	error(const std::string &message);

	private:
		std::string		_path;
		std::ofstream	_file;
		bool			_syslog;
		LogLevel		_level;
		void			write(LogLevel level, const std::string &message);
};

#endif
