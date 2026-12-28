#include "Shell.hpp"
#include "Command.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <readline/history.h>
#include <readline/readline.h>
#include <unistd.h>
#include <vector>

static Shell	*g_shell = nullptr;

static const char	*g_commands[] = {
	"status", "start", "stop", "restart", "attach", "fg", "reload",
	"shutdown", "quit", "exit", "help", nullptr
};

void	shellHandleLine(char *line)
{
	if (g_shell)
		g_shell->acceptLine(line);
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
	: _supervisor(supervisor), _interactive(false), _started(false), _attached(false), _attach_pending(false)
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
	if (_attached)
	{
		_console.restore();
		_supervisor.detach();
		_attached = false;
		std::cout << std::endl;
	}
	else if (_interactive)
		rl_callback_handler_remove();
	g_shell = nullptr;
	_started = false;
}

void	Shell::acceptLine(char *line)
{
	std::string	input;
	std::string	reply;

	if (!line)
	{
		_supervisor.requestShutdown();
		return ;
	}
	input = line;
	if (!input.empty() && _interactive)
		add_history(line);
	reply = executeCommand(_supervisor, input);
	if (!reply.empty())
		std::cout << reply;
	free(line);
	if (_supervisor.isAttached())
	{
		_attach_pending = true;
		return ;
	}
	if (!_interactive && _supervisor.isRunning())
		std::cout << "taskmaster> " << std::flush;
}

void	Shell::beginAttach(void)
{
	std::cout << std::flush;
	if (_interactive)
	{
		rl_callback_handler_remove();
		std::cout << "\r\033[K" << std::flush;
	}
	_attached = true;
	_console.enable();
	updateAttach();
}

void	Shell::endAttach(void)
{
	_console.restore();
	_supervisor.detach();
	_attached = false;
	std::cout << "\n[detached]" << std::endl;
	if (_interactive)
		rl_callback_handler_install("taskmaster> ", shellHandleLine);
	else
		std::cout << "taskmaster> " << std::flush;
}

void	Shell::updateAttach(void)
{
	std::string	output;

	if (_attach_pending)
	{
		_attach_pending = false;
		beginAttach();
		return ;
	}
	if (!_attached)
		return ;
	output = _supervisor.takeAttachOutput();
	writeAll(STDOUT_FILENO, output.data(), output.size());
	if (!_supervisor.isAttached())
		endAttach();
}

void	Shell::forwardInput(void)
{
	char	buf[1024];
	ssize_t	nread;
	char	*detach_at;

	nread = read(STDIN_FILENO, buf, sizeof(buf));
	if (nread <= 0)
	{
		endAttach();
		return ;
	}
	detach_at = static_cast<char *>(std::memchr(buf, DETACH_KEY, static_cast<std::size_t>(nread)));
	if (detach_at)
	{
		_supervisor.writeAttachInput(buf, static_cast<std::size_t>(detach_at - buf));
		endAttach();
		return ;
	}
	_supervisor.writeAttachInput(buf, static_cast<std::size_t>(nread));
}

void	Shell::onInput(void)
{
	if (_attached)
	{
		forwardInput();
		return ;
	}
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
