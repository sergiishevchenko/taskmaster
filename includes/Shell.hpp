#ifndef SHELL_HPP
# define SHELL_HPP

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
		bool	interactive(void) const;
		std::vector<std::string>	completionTargets(void) const;

	private:
		Supervisor	&_supervisor;
		bool		_interactive;
		bool		_started;
};

void	shellHandleLine(char *line);

#endif
