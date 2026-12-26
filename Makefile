NAME		= taskmaster

CXX			= c++
CXXFLAGS	= -Wall -Wextra -Werror -std=c++17 -Iincludes
LDFLAGS		=

SRCS		= src/main.cpp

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
