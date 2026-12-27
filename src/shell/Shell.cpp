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

Shell::Shell(Supervisor &supervisor)
	: _supervisor(supervisor), _interactive(false), _started(false)
{
}

bool	Shell::interactive(void) const
{
	return (_interactive);
}

void	Shell::start(void)
{
	_interactive = isatty(STDIN_FILENO);
	g_shell = this;
	_started = true;
	if (_interactive)
	{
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
