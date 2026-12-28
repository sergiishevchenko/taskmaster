#include "Client.hpp"
#include "Config.hpp"
#include "Console.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <readline/history.h>
#include <readline/readline.h>
#include <sstream>
#include <unistd.h>
#include <vector>

static const char	*g_commands[] = {
	"status", "start", "stop", "restart", "attach", "fg", "reload",
	"shutdown", "quit", "exit", "help", nullptr
};

static char	*dupMatch(const std::string &value)
{
	char	*copy;

	copy = static_cast<char *>(std::malloc(value.size() + 1));
	if (copy)
		std::strcpy(copy, value.c_str());
	return (copy);
}

static char	*commandGenerator(const char *text, int state)
{
	static int			index;
	static std::size_t	length;

	if (state == 0)
	{
		index = 0;
		length = std::strlen(text);
	}
	while (g_commands[index])
	{
		const char	*value;

		value = g_commands[index++];
		if (std::strncmp(value, text, length) == 0)
			return (dupMatch(value));
	}
	return (nullptr);
}

static char	**clientCompletion(const char *text, int start, int end)
{
	(void)end;
	rl_attempted_completion_over = 1;
	if (start != 0)
		return (nullptr);
	return (rl_completion_matches(text, commandGenerator));
}

static bool	isCommandName(const std::string &value)
{
	int	i;

	i = 0;
	while (g_commands[i])
	{
		if (value == g_commands[i])
			return (true);
		++i;
	}
	return (false);
}

static std::string	joinArgs(int argc, char **argv, int start)
{
	std::ostringstream	out;
	int					i;

	for (i = start; i < argc; ++i)
	{
		if (i > start)
			out << " ";
		out << argv[i];
	}
	return (out.str());
}

static std::string	sendCommand(Client &client, const std::string &line)
{
	if (isAttachCommand(line))
		return (client.attach(line));
	return (client.request(line));
}

static int	runOnce(Client &client, const std::string &line)
{
	std::string	reply;

	reply = sendCommand(client, line);
	if (!reply.empty())
		std::cout << reply;
	return (0);
}

static int	runInteractive(Client &client)
{
	bool		interactive;
	std::string	line;
	std::string	reply;
	char		*raw;

	interactive = isatty(STDIN_FILENO);
	if (interactive)
	{
		rl_attempted_completion_function = clientCompletion;
		using_history();
	}
	while (true)
	{
		if (interactive)
		{
			raw = readline("taskmasterctl> ");
			if (!raw)
			{
				std::cout << std::endl;
				break ;
			}
			line = raw;
			if (!line.empty())
				add_history(raw);
			free(raw);
		}
		else if (!std::getline(std::cin, line))
			break ;
		if (line.empty())
			continue ;
		std::cout << std::flush;
		reply = sendCommand(client, line);
		if (!reply.empty())
			std::cout << reply;
		if (line == "shutdown" || line == "quit" || line == "exit")
			break ;
	}
	return (0);
}

int	main(int argc, char **argv)
{
	std::string	config_path;
	std::string	sockfile;
	int			command_start;
	Config		config;

	sockfile = "/tmp/taskmaster.sock";
	command_start = 1;
	if (argc >= 2 && !isCommandName(argv[1]))
	{
		config_path = argv[1];
		command_start = 2;
	}
	try
	{
		if (!config_path.empty())
		{
			config = loadConfig(config_path);
			sockfile = config.sockfile;
		}
		Client	client(sockfile);

		if (command_start < argc)
			return (runOnce(client, joinArgs(argc, argv, command_start)));
		return (runInteractive(client));
	}
	catch (const std::exception &e)
	{
		std::cerr << "taskmasterctl: " << e.what() << std::endl;
		return (1);
	}
}
