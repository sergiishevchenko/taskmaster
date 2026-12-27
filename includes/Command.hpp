#ifndef COMMAND_HPP
# define COMMAND_HPP

# include "Supervisor.hpp"

# include <string>
# include <vector>

std::vector<std::string>	splitCommandLine(const std::string &input);
std::string					helpText(const std::string &topic);
std::string					executeCommand(Supervisor &supervisor, const std::string &line);

#endif
