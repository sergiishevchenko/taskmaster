#include "Config.hpp"
#include "Logger.hpp"
#include "Supervisor.hpp"

#include <iostream>

int	main(int argc, char **argv)
{
	Config	config;

	if (argc != 2)
	{
		std::cerr << "usage: " << argv[0] << " <config.yaml>" << std::endl;
		return (1);
	}
	try
	{
		config = loadConfig(argv[1]);
		Logger		logger(config.logfile);
		Supervisor	supervisor(config, logger, argv[1]);

		if (config.syslog)
			logger.enableSyslog();
		logger.info("configuration loaded from " + std::string(argv[1]));
		logger.info("taskmaster started");
		supervisor.run();
	}
	catch (const std::exception &e)
	{
		std::cerr << "taskmaster: " << e.what() << std::endl;
		return (1);
	}
	return (0);
}
