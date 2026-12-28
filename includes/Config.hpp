#ifndef CONFIG_HPP
# define CONFIG_HPP

# include <map>
# include <string>
# include <vector>
# include <sys/types.h>

enum class AutoRestart
{
	Always,
	Never,
	Unexpected
};

struct ProgramConfig
{
	std::string							name;
	std::string							cmd;
	std::vector<std::string>			args;
	int									numprocs;
	bool								autostart;
	AutoRestart							autorestart;
	std::vector<int>					exitcodes;
	int									starttime;
	int									startretries;
	int									stopsignal;
	int									stoptime;
	std::string							stdout_path;
	std::string							stderr_path;
	bool								stdout_discard;
	bool								stderr_discard;
	std::map<std::string, std::string>	env;
	std::string							workingdir;
	std::string							user;
	mode_t								umask_value;
	bool								has_umask;
	bool								pty;
};

struct Config
{
	std::string					logfile;
	std::string					sockfile;
	std::string					pidfile;
	std::string					user;
	bool						syslog;
	std::string					loglevel;
	std::string					webhook;
	std::vector<ProgramConfig>	programs;
};

Config	loadConfig(const std::string &path);

#endif
