NAME = ircserv
CXX = c++
CPPFLAGS = -Iinclude
CXXFLAGS = -Wall -Wextra -Werror -std=c++98
SRC = src/main.cpp src/Server.cpp src/Commands.cpp src/Channels.cpp
OBJ = $(SRC:src/%.cpp=build/%.o)

all: $(NAME)

$(NAME): $(OBJ)
	$(CXX) $(CXXFLAGS) $(OBJ) -o $@

build/%.o: src/%.cpp include/Server.hpp | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

build:
	mkdir -p $@

clean:
	$(RM) -r build

fclean: clean
	$(RM) $(NAME)

re: fclean
	$(MAKE) all

.PHONY: all clean fclean re
