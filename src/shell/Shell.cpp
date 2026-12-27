#include "Shell.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <readline/history.h>
#include <readline/readline.h>
#include <unistd.h>

static Shell	*g_shell = nullptr;

void	shellHandleLine(char *line)
{
	if (g_shell)
		g_shell->acceptLine(line);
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
	std::string	input;

	if (!line)
	{
		_supervisor.requestShutdown();
		return ;
	}
	input = line;
	if (!input.empty() && _interactive)
		add_history(line);
	if (!input.empty())
		std::cout << "unknown command: " << input << std::endl;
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
