#ifndef PTY_HPP
# define PTY_HPP

struct PtyPair
{
	int	master;
	int	slave;
};

PtyPair	openPty(void);
void	enterPty(int slave);

#endif
