#ifndef CLIENT_HPP
# define CLIENT_HPP

# include <string>

class Client
{
	public:
		explicit Client(const std::string &sockfile);
		~Client(void);
		std::string	request(const std::string &line);
		std::string	attach(const std::string &line);

	private:
		std::string	_sockfile;
		int			_fd;
		void		connectSocket(void);
		void		writeLine(const std::string &line);
		std::string	readReply(std::string buffer);
		void		bridgeConsole(const std::string &initial);
};

#endif
