#include "Supervisor.hpp"
#include "Shell.hpp"

#include <poll.h>
#include <unistd.h>
#include <vector>

static struct pollfd	readableFd(int fd)
{
	struct pollfd	pfd;

	pfd.fd = fd;
	pfd.events = POLLIN;
	pfd.revents = 0;
	return (pfd);
}

void	Supervisor::run(void)
{
	Shell	shell(*this);

	prepare();
	shell.start();
	while (_running)
	{
		std::vector<struct pollfd>	pfds;
		std::vector<int>			ptys;
		int							ready;

		pfds.push_back(readableFd(_signal_pipe[0]));
		pfds.push_back(readableFd(STDIN_FILENO));
		ptys = ptyFds();
		for (std::size_t i = 0; i < ptys.size(); ++i)
			pfds.push_back(readableFd(ptys[i]));
		ready = poll(pfds.data(), pfds.size(), 200);
		if (ready > 0 && (pfds[0].revents & POLLIN))
			drainSignals();
		if (ready > 0 && (pfds[1].revents & (POLLIN | POLLHUP)))
			shell.onInput();
		tick();
		shell.updateAttach();
	}
	shell.stop();
	finish();
}
