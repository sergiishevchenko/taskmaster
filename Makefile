NAME		= taskmaster
DAEMON		= taskmasterd
CLIENT		= taskmasterctl

CXX			= c++
CXXFLAGS	= -Wall -Wextra -Werror -std=c++17 -Iincludes
LDFLAGS		= -lyaml-cpp
CTL_LDFLAGS	= -lyaml-cpp -lreadline

UNAME_S		:= $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
	YAML_PREFIX	:= $(shell brew --prefix yaml-cpp 2>/dev/null)
	ifneq ($(YAML_PREFIX),)
		CXXFLAGS	+= -I$(YAML_PREFIX)/include
		LDFLAGS		+= -L$(YAML_PREFIX)/lib
		CTL_LDFLAGS	+= -L$(YAML_PREFIX)/lib
	endif
	READLINE_PREFIX	:= $(shell brew --prefix readline 2>/dev/null)
	ifneq ($(READLINE_PREFIX),)
		CXXFLAGS	+= -I$(READLINE_PREFIX)/include
		CTL_LDFLAGS	+= -L$(READLINE_PREFIX)/lib
	endif
endif

COMMON		= src/config/Config.cpp \
			  src/core/Process.cpp \
			  src/core/Privileges.cpp \
			  src/core/Pty.cpp \
			  src/core/Supervisor.cpp \
			  src/core/SupervisorPty.cpp \
			  src/core/Command.cpp \
			  src/log/Logger.cpp \
			  src/log/Webhook.cpp

CTL_SRCS	= src/main.cpp \
			  src/core/SupervisorShell.cpp \
			  src/shell/Shell.cpp \
			  src/shell/Console.cpp \
			  $(COMMON)

DAEMON_SRCS	= src/main_daemon.cpp \
			  src/ipc/Daemon.cpp \
			  $(COMMON)

CLIENT_SRCS	= src/main_ctl.cpp \
			  src/ipc/Client.cpp \
			  src/shell/Console.cpp \
			  src/config/Config.cpp

CTL_OBJS	= $(CTL_SRCS:.cpp=.o)
DAEMON_OBJS	= $(DAEMON_SRCS:.cpp=.o)
CLIENT_OBJS	= $(CLIENT_SRCS:.cpp=.o)
OBJS		= $(CTL_OBJS) $(DAEMON_OBJS) $(CLIENT_OBJS)
DEPS		= $(OBJS:.o=.d)

GREEN		= \033[1;32m
YELLOW		= \033[1;33m
CYAN		= \033[1;36m
RESET		= \033[0m

all: compile_flags.txt $(NAME) $(DAEMON) $(CLIENT)

compile_flags.txt: Makefile
	@printf '%s\n' $(CXXFLAGS) > $@

$(NAME): $(CTL_OBJS)
	@printf "$(CYAN)Linking $(NAME)...$(RESET)\n"
	@$(CXX) $(CXXFLAGS) $(CTL_OBJS) -o $(NAME) $(CTL_LDFLAGS)
	@printf "$(GREEN)Ready: ./$(NAME)$(RESET)\n"

$(DAEMON): $(DAEMON_OBJS)
	@printf "$(CYAN)Linking $(DAEMON)...$(RESET)\n"
	@$(CXX) $(CXXFLAGS) $(DAEMON_OBJS) -o $(DAEMON) $(LDFLAGS)
	@printf "$(GREEN)Ready: ./$(DAEMON)$(RESET)\n"

$(CLIENT): $(CLIENT_OBJS)
	@printf "$(CYAN)Linking $(CLIENT)...$(RESET)\n"
	@$(CXX) $(CXXFLAGS) $(CLIENT_OBJS) -o $(CLIENT) $(CTL_LDFLAGS)
	@printf "$(GREEN)Ready: ./$(CLIENT)$(RESET)\n"

%.o: %.cpp
	@printf "$(YELLOW)Compiling $<...$(RESET)\n"
	@$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

clean:
	@rm -f $(OBJS) $(DEPS)
	@printf "$(YELLOW)Objects removed$(RESET)\n"

fclean: clean
	@rm -f $(NAME) $(DAEMON) $(CLIENT) *.log
	@printf "$(YELLOW)binaries removed$(RESET)\n"

re: fclean all

-include $(DEPS)

.PHONY: all clean fclean re
