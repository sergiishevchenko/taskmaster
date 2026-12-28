#include "Command.hpp"

#include <sstream>

std::vector<std::string>	splitCommandLine(const std::string &input)
{
	std::vector<std::string>	words;
	std::istringstream			stream(input);
	std::string					word;

	while (stream >> word)
		words.push_back(word);
	return (words);
}

std::string	helpText(const std::string &topic)
{
	if (topic == "status")
		return ("status [name...]  show process status\n");
	if (topic == "start")
		return ("start <name|all>  start processes\n");
	if (topic == "stop")
		return ("stop <name|all>   stop processes\n");
	if (topic == "restart")
		return ("restart <name|all>  restart processes\n");
	if (topic == "reload")
		return ("reload            reload configuration\n");
	if (topic == "shutdown" || topic == "quit" || topic == "exit")
		return ("shutdown          stop taskmaster\n");
	if (topic == "attach" || topic == "fg")
		return ("attach <name>     attach console to a pty process, Ctrl-] detaches\n");
	return ("commands: status start stop restart attach fg reload shutdown quit exit help\n");
}

std::string	executeCommand(Supervisor &supervisor, const std::string &line)
{
	std::vector<std::string>	words;
	std::vector<std::string>	args;

	words = splitCommandLine(line);
	if (words.empty())
		return ("");
	supervisor.logCommand(line);
	args.assign(words.begin() + 1, words.end());
	if (words[0] == "status")
		return (supervisor.statusText(args));
	if (words[0] == "start")
		return (supervisor.startTargets(args));
	if (words[0] == "stop")
		return (supervisor.stopTargets(args));
	if (words[0] == "restart")
		return (supervisor.restartTargets(args));
	if (words[0] == "attach" || words[0] == "fg")
		return (supervisor.attachTarget(args));
	if (words[0] == "reload")
	{
		if (supervisor.reloadConfig())
			return ("configuration reloaded\n");
		return ("reload failed\n");
	}
	if (words[0] == "shutdown" || words[0] == "quit" || words[0] == "exit")
	{
		supervisor.requestShutdown();
		return ("shutting down\n");
	}
	if (words[0] == "help")
		return (helpText(args.empty() ? "" : args[0]));
	return ("unknown command: " + words[0] + "\n");
}
