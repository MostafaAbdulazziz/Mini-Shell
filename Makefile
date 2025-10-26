## you have command.cc command.h tokenizer.cc tokenizer.h you need compile them and link
## them to one object file called  : "myshell" 
## so we should run make , that will create our object myshell ,
## ./myshell should run your application 
# Makefile for Mini Shell

# Compiler
CXX = g++

# Compiler flags
CXXFLAGS = -Wall -Wextra -std=c++11 -g

# Target executable
TARGET = myshell

# Source files
SOURCES = command.cc tokenizer.cc

# Object files
OBJECTS = $(SOURCES:.cc=.o)

# Header files
HEADERS = command.h tokenizer.h

# Default target
all: $(TARGET)

# Link object files to create executable
$(TARGET): $(OBJECTS)
	$(CXX) $(CXXFLAGS) -o $(TARGET) $(OBJECTS)

# Compile source files to object files
%.o: %.cc $(HEADERS)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Clean build files
clean:
	rm -f $(OBJECTS) $(TARGET) process_log.txt

# Clean and rebuild
rebuild: clean all

# Run the shell
run: $(TARGET)
	./$(TARGET)

# Phony targets
.PHONY: all clean rebuild run