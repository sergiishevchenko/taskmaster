#include "Logger.hpp"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <stdexcept>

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

Logger::Logger(const std::string &path)
{
	_file.open(path.c_str(), std::ios::out | std::ios::app);
	if (!_file.is_open())
		throw std::runtime_error("cannot open log file: " + path);
}

void	Logger::write(const std::string &level, const std::string &message)
{
	_file << timestampNow() << " " << level << " " << message << std::endl;
	_file.flush();
}

void	Logger::info(const std::string &message)
{
	write("INFO", message);
}

void	Logger::error(const std::string &message)
{
	write("ERROR", message);
}
