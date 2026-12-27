#include "Shell.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <readline/history.h>
#include <readline/readline.h>
#include <sstream>
#include <unistd.h>
#include <vector>

static Shell	*g_shell = nullptr;

static const char	*g_commands[] = {
	"status", "start", "stop", "restart", "reload",
	"shutdown", "quit", "exit", "help", nullptr
};

void	shellHandleLine(char *line)
{
	if (g_shell)
		g_shell->acceptLine(line);
}

static std::vector<std::string>	splitWords(const std::string &input)
{
	std::vector<std::string>	words;
	std::istringstream			stream(input);
	std::string					word;

	while (stream >> word)
		words.push_back(word);
	return (words);
}

static char	*dupMatch(const std::string &value)
{
	char	*copy;

	copy = static_cast<char *>(malloc(value.size() + 1));
	if (copy)
		std::strcpy(copy, value.c_str());
	return (copy);
}

static char	*commandGenerator(const char *text, int state)
{
	static int			index;
	static std::size_t	length;
	static std::vector<std::string>	matches;

	if (state == 0)
	{
		index = 0;
		length = std::strlen(text);
		matches.clear();
		if (g_shell && rl_completion_quote_character == 0 && rl_point > 0
			&& std::string(rl_line_buffer).find(' ') != std::string::npos)
			matches = g_shell->completionTargets();
		else
		{
			for (int i = 0; g_commands[i]; ++i)
				matches.push_back(g_commands[i]);
		}
	}
	while (index < static_cast<int>(matches.size()))
	{
		const std::string	&value = matches[index++];

		if (value.compare(0, length, text) == 0)
			return (dupMatch(value));
	}
	return (nullptr);
}

static char	**shellCompletion(const char *text, int start, int end)
{
	(void)end;
	rl_attempted_completion_over = 1;
	(void)start;
	return (rl_completion_matches(text, commandGenerator));
}

Shell::Shell(Supervisor &supervisor)
	: _supervisor(supervisor), _interactive(false), _started(false)
{
}

bool	Shell::interactive(void) const
{
	return (_interactive);
}

std::vector<std::string>	Shell::completionTargets(void) const
{
	return (_supervisor.targetNames());
}

static std::string	helpText(const std::string &topic)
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
	return ("commands: status start stop restart reload shutdown quit exit help\n");
}

void	Shell::start(void)
{
	_interactive = isatty(STDIN_FILENO);
	g_shell = this;
	_started = true;
	if (_interactive)
	{
		rl_attempted_completion_function = shellCompletion;
		rl_callback_handler_install("taskmaster> ", shellHandleLine);
		using_history();
	}
	else
		std::cout << "taskmaster> " << std::flush;
}

void	Shell::stop(void)
{
	if (!_started)
		return ;
	if (_interactive)
		rl_callback_handler_remove();
	g_shell = nullptr;
	_started = false;
}

void	Shell::acceptLine(char *line)
{
	std::string					input;
	std::vector<std::string>	words;
	std::vector<std::string>	args;

	if (!line)
	{
		_supervisor.requestShutdown();
		return ;
	}
	input = line;
	if (!input.empty() && _interactive)
		add_history(line);
	words = splitWords(input);
	if (!words.empty())
	{
		args.assign(words.begin() + 1, words.end());
		if (words[0] == "status")
			std::cout << _supervisor.statusText(args);
		else if (words[0] == "start")
			std::cout << _supervisor.startTargets(args);
		else if (words[0] == "stop")
			std::cout << _supervisor.stopTargets(args);
		else if (words[0] == "restart")
			std::cout << _supervisor.restartTargets(args);
		else if (words[0] == "reload")
		{
			if (_supervisor.reloadConfig())
				std::cout << "configuration reloaded" << std::endl;
			else
				std::cout << "reload failed" << std::endl;
		}
		else if (words[0] == "shutdown" || words[0] == "quit" || words[0] == "exit")
			_supervisor.requestShutdown();
		else if (words[0] == "help")
			std::cout << helpText(args.empty() ? "" : args[0]);
		else
			std::cout << "unknown command: " << words[0] << std::endl;
	}
	free(line);
	if (!_interactive && _supervisor.isRunning())
		std::cout << "taskmaster> " << std::flush;
}

void	Shell::onInput(void)
{
	if (_interactive)
	{
		rl_callback_read_char();
		return ;
	}
	std::string	line;

	if (!std::getline(std::cin, line))
	{
		_supervisor.requestShutdown();
		return ;
	}
	acceptLine(strdup(line.c_str()));
}
