#include "Supervisor.hpp"
#include "Shell.hpp"

#include <poll.h>
#include <unistd.h>

void	Supervisor::run(void)
{
	Shell	shell(*this);

	prepare();
	shell.start();
	while (_running)
	{
		struct pollfd	pfds[2];
		int				ready;

		pfds[0].fd = _signal_pipe[0];
		pfds[0].events = POLLIN;
		pfds[0].revents = 0;
		pfds[1].fd = STDIN_FILENO;
		pfds[1].events = POLLIN;
		pfds[1].revents = 0;
		ready = poll(pfds, 2, 200);
		if (ready > 0 && (pfds[0].revents & POLLIN))
			drainSignals();
		if (ready > 0 && (pfds[1].revents & (POLLIN | POLLHUP)))
			shell.onInput();
		tick();
	}
	shell.stop();
	finish();
}
