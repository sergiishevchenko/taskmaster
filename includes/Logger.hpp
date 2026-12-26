#ifndef LOGGER_HPP
# define LOGGER_HPP

# include <fstream>
# include <string>

class Logger
{
	public:
		explicit Logger(const std::string &path);
		void	info(const std::string &message);
		void	error(const std::string &message);

	private:
		std::ofstream	_file;
		void			write(const std::string &level, const std::string &message);
};

#endif
