#include "Config.hpp"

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
	}
	catch (const std::exception &e)
	{
		std::cerr << "taskmaster: " << e.what() << std::endl;
		return (1);
	}
	std::cout << "logfile: " << config.logfile << std::endl;
	for (std::size_t i = 0; i < config.programs.size(); ++i)
	{
		std::cout << "program: " << config.programs[i].name
			<< " cmd=" << config.programs[i].cmd
			<< " numprocs=" << config.programs[i].numprocs
			<< " autostart=" << config.programs[i].autostart
			<< " starttime=" << config.programs[i].starttime
			<< std::endl;
	}
	return (0);
}
