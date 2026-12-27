NAME		= taskmaster

CXX			= c++
CXXFLAGS	= -Wall -Wextra -Werror -std=c++17 -Iincludes
LDFLAGS		= -lyaml-cpp -lreadline

UNAME_S		:= $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
	YAML_PREFIX	:= $(shell brew --prefix yaml-cpp 2>/dev/null)
	ifneq ($(YAML_PREFIX),)
		CXXFLAGS	+= -I$(YAML_PREFIX)/include
		LDFLAGS		+= -L$(YAML_PREFIX)/lib
	endif
	READLINE_PREFIX	:= $(shell brew --prefix readline 2>/dev/null)
	ifneq ($(READLINE_PREFIX),)
		CXXFLAGS	+= -I$(READLINE_PREFIX)/include
		LDFLAGS		+= -L$(READLINE_PREFIX)/lib
	endif
endif

SRCS		= src/main.cpp \
			  src/config/Config.cpp \
			  src/core/Process.cpp \
			  src/core/Supervisor.cpp \
			  src/core/Command.cpp \
			  src/log/Logger.cpp \
			  src/shell/Shell.cpp

OBJS		= $(SRCS:.cpp=.o)
DEPS		= $(SRCS:.cpp=.d)

GREEN		= \033[1;32m
YELLOW		= \033[1;33m
CYAN		= \033[1;36m
RESET		= \033[0m

all: $(NAME)

$(NAME): $(OBJS)
	@printf "$(CYAN)Linking $(NAME)...$(RESET)\n"
	@$(CXX) $(CXXFLAGS) $(OBJS) -o $(NAME) $(LDFLAGS)
	@printf "$(GREEN)Ready: ./$(NAME)$(RESET)\n"

%.o: %.cpp
	@printf "$(YELLOW)Compiling $<...$(RESET)\n"
	@$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

clean:
	@rm -f $(OBJS) $(DEPS)
	@printf "$(YELLOW)Objects removed$(RESET)\n"

fclean: clean
	@rm -f $(NAME)
	@printf "$(YELLOW)$(NAME) removed$(RESET)\n"

re: fclean all

-include $(DEPS)

.PHONY: all clean fclean re
