#include "Config.hpp"
#include "Logger.hpp"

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
		Logger	logger(config.logfile);

		logger.info("configuration loaded from " + std::string(argv[1]));
		logger.info("taskmaster started");
		std::cout << "taskmaster: loaded " << config.programs.size()
			<< " program(s), logging to " << config.logfile << std::endl;
	}
	catch (const std::exception &e)
	{
		std::cerr << "taskmaster: " << e.what() << std::endl;
		return (1);
	}
	return (0);
}
