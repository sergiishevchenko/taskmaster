#include "Logger.hpp"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <syslog.h>

static std::string	timestampNow(void)
{
	std::chrono::system_clock::time_point	now;
	std::time_t								raw;
	std::tm									local;
	std::ostringstream						out;

	now = std::chrono::system_clock::now();
	raw = std::chrono::system_clock::to_time_t(now);
	localtime_r(&raw, &local);
	out << std::put_time(&local, "%Y-%m-%d %H:%M:%S");
	return (out.str());
}

static const char	*levelName(LogLevel level)
{
	if (level == LogLevel::Debug)
		return ("DEBUG");
	if (level == LogLevel::Info)
		return ("INFO");
	if (level == LogLevel::Warn)
		return ("WARN");
	return ("ERROR");
}

static int	syslogPriority(LogLevel level)
{
	if (level == LogLevel::Debug)
		return (LOG_DEBUG);
	if (level == LogLevel::Info)
		return (LOG_INFO);
	if (level == LogLevel::Warn)
		return (LOG_WARNING);
	return (LOG_ERR);
}

Logger::Logger(const std::string &path)
	: _path(path), _syslog(false), _level(LogLevel::Info)
{
	_file.open(_path.c_str(), std::ios::out | std::ios::app);
	if (!_file.is_open())
		throw std::runtime_error("cannot open log file: " + path);
}

Logger::~Logger(void)
{
	if (_syslog)
		closelog();
}

void	Logger::enableSyslog(void)
{
	if (_syslog)
		return ;
	openlog("taskmaster", LOG_PID, LOG_DAEMON);
	_syslog = true;
}

void	Logger::setLevel(LogLevel level)
{
	_level = level;
}

bool	Logger::reopen(void)
{
	std::ofstream	next(_path.c_str(), std::ios::out | std::ios::app);

	if (!next.is_open())
		return (false);
	_file.close();
	_file.swap(next);
	return (true);
}

void	Logger::write(LogLevel level, const std::string &message)
{
	if (level < _level)
		return ;
	_file << timestampNow() << " " << levelName(level) << " " << message << std::endl;
	_file.flush();
	if (_syslog)
		syslog(syslogPriority(level), "%s", message.c_str());
}

void	Logger::debug(const std::string &message)
{
	write(LogLevel::Debug, message);
}

void	Logger::info(const std::string &message)
{
	write(LogLevel::Info, message);
}

void	Logger::warn(const std::string &message)
{
	write(LogLevel::Warn, message);
}

void	Logger::error(const std::string &message)
{
	write(LogLevel::Error, message);
}
