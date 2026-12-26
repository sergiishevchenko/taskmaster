#include <iostream>

int	main(int argc, char **argv)
{
	if (argc != 2)
	{
		std::cerr << "usage: " << argv[0] << " <config.yaml>" << std::endl;
		return (1);
	}
	std::cout << "taskmaster: config " << argv[1] << std::endl;
	return (0);
}
