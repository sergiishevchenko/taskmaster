#include "Config.hpp"
#include "Logger.hpp"
#include "Process.hpp"

#include <iostream>
#include <sstream>
#include <sys/wait.h>
#include <vector>

int	main(int argc, char **argv)
{
	Config					config;
	std::vector<Process>	processes;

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
		for (std::size_t i = 0; i < config.programs.size(); ++i)
		{
			Process	process;

			if (!config.programs[i].autostart)
				continue ;
			process.name = config.programs[i].name;
			process.pid = spawnProcess(config.programs[i]);
			process.alive = true;
			processes.push_back(process);
			std::ostringstream	line;
			line << "started " << process.name << " pid=" << process.pid;
			logger.info(line.str());
			std::cout << line.str() << std::endl;
		}
		for (std::size_t i = 0; i < processes.size(); ++i)
			waitpid(processes[i].pid, nullptr, 0);
	}
	catch (const std::exception &e)
	{
		std::cerr << "taskmaster: " << e.what() << std::endl;
		return (1);
	}
	return (0);
}
