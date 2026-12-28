#include "Config.hpp"
#include "Daemon.hpp"
#include "Logger.hpp"
#include "Supervisor.hpp"

#include <iostream>
#include <string>

static void	printUsage(const char *prog)
{
	std::cerr << "usage: " << prog << " [-n] <config.yaml>" << std::endl;
}

int	main(int argc, char **argv)
{
	Config		config;
	std::string	config_path;
	bool		nodaemon;
	int			i;

	nodaemon = false;
	config_path.clear();
	for (i = 1; i < argc; ++i)
	{
		if (std::string(argv[i]) == "-n")
			nodaemon = true;
		else if (config_path.empty())
			config_path = argv[i];
		else
		{
			printUsage(argv[0]);
			return (1);
		}
	}
	if (config_path.empty())
	{
		printUsage(argv[0]);
		return (1);
	}
	try
	{
		config = loadConfig(config_path);
		Logger		logger(config.logfile);
		Supervisor	supervisor(config, logger, config_path);
		Daemon		daemon(config, logger, supervisor, nodaemon);

		if (config.syslog)
			logger.enableSyslog();
		logger.info("configuration loaded from " + config_path);
		daemon.run();
	}
	catch (const std::exception &e)
	{
		std::cerr << "taskmasterd: " << e.what() << std::endl;
		return (1);
	}
	return (0);
}
