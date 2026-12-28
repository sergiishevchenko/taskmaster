#ifndef SHELL_HPP
# define SHELL_HPP

# include "Console.hpp"
# include "Supervisor.hpp"

# include <string>
# include <vector>

class Shell
{
	public:
		explicit Shell(Supervisor &supervisor);
		void	start(void);
		void	stop(void);
		void	onInput(void);
		void	acceptLine(char *line);
		void	updateAttach(void);
		bool	interactive(void) const;
		std::vector<std::string>	completionTargets(void) const;

	private:
		Supervisor	&_supervisor;
		bool		_interactive;
		bool		_started;
		bool		_attached;
		bool		_attach_pending;
		RawConsole	_console;
		void		beginAttach(void);
		void		endAttach(void);
		void		forwardInput(void);
};

void	shellHandleLine(char *line);

#endif
