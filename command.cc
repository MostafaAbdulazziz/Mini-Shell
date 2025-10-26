// command.cc file
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <string.h>
#include <signal.h>
#include <fcntl.h>
#include <time.h>
#include <glob.h>
#include <wordexp.h>
#include <vector>
#include <string>
#include <cctype>
#include <iostream>
#include <sstream>
#include <dirent.h>
#include <algorithm>
#include "command.h"
#include "tokenizer.h"

// Log file for process termination
FILE* logFile = nullptr;

// Signal handler for SIGCHLD (for background processes)
void sigchld_handler(int sig) {
    (void)sig; // Suppress unused parameter warning
    int status;
    pid_t pid;
    
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        if (logFile) {
            time_t now = time(nullptr);
            char* timestr = ctime(&now);
            // Remove newline from ctime
            if (timestr) {
                size_t len = strlen(timestr);
                if (len > 0 && timestr[len-1] == '\n') {
                    timestr[len-1] = '\0';
                }
            }
            fprintf(logFile, "[%s] Child process %d terminated with status %d\n", 
                    timestr, pid, WEXITSTATUS(status));
            fflush(logFile);
        }
    }
}

// Signal handler for SIGINT (Ctrl-C)
void sigint_handler(int sig) {
    (void)sig; // Suppress unused parameter warning
    printf("\n");
    Command::_currentCommand.prompt();
}

// Wildcard expansion function
std::vector<std::string> expandWildcard(const std::string& pattern) {
    std::vector<std::string> results;
    
    // Check if pattern contains wildcards
    if (pattern.find('*') == std::string::npos && pattern.find('?') == std::string::npos) {
        results.push_back(pattern);
        return results;
    }
    
    glob_t globbuf;
    int ret = glob(pattern.c_str(), GLOB_NOCHECK | GLOB_TILDE, nullptr, &globbuf);
    
    if (ret == 0) {
        for (size_t i = 0; i < globbuf.gl_pathc; i++) {
            results.push_back(globbuf.gl_pathv[i]);
        }
        globfree(&globbuf);
    } else {
        results.push_back(pattern);
    }
    
    // Sort results for consistent output
    std::sort(results.begin(), results.end());
    
    return results;
}

void parse(std::vector<Token>& tokens) {
    Command currentCommand;
    SimpleCommand* currentSimpleCommand = new SimpleCommand();
    
    bool expectingFilename = false;
    TokenType redirectType = TOKEN_EOF;
    
    for (size_t i = 0; i < tokens.size(); i++) {
        Token& token = tokens[i];
        
        if (token.type == TOKEN_EOF) {
            break;
        }
        
        // Handle filenames after redirection operators
        if (expectingFilename) {
            if (token.type == TOKEN_ARGUMENT || token.type == TOKEN_COMMAND) {
                char* filename = strdup(token.value.c_str());
                
                if (redirectType == TOKEN_REDIRECT || redirectType == TOKEN_APPEND) {
                    if (currentCommand._outFile) {
                        free(currentCommand._outFile);
                    }
                    currentCommand._outFile = filename;
                    if (redirectType == TOKEN_APPEND) {
                        currentCommand._append = 1;
                    }
                } else if (redirectType == TOKEN_INPUT) {
                    if (currentCommand._inputFile) {
                        free(currentCommand._inputFile);
                    }
                    currentCommand._inputFile = filename;
                } else if (redirectType == TOKEN_ERROR) {
                    if (currentCommand._errFile) {
                        free(currentCommand._errFile);
                    }
                    currentCommand._errFile = filename;
                } else if (redirectType == TOKEN_REDIRECT_AND_ERROR) {
                    if (currentCommand._outFile) {
                        free(currentCommand._outFile);
                    }
                    if (currentCommand._errFile) {
                        free(currentCommand._errFile);
                    }
                    currentCommand._outFile = strdup(filename);
                    currentCommand._errFile = filename;
                    currentCommand._out_error = 1;
                }
                
                expectingFilename = false;
                redirectType = TOKEN_EOF;
            } else {
                fprintf(stderr, "Error: Expected filename after redirection operator\n");
                currentCommand.clear();
                delete currentSimpleCommand;
                Command::_currentCommand.prompt();
                return;
            }
        }
        // Handle pipe operator
        else if (token.type == TOKEN_PIPE) {
            if (currentSimpleCommand->_numberOfArguments > 0) {
                currentCommand.insertSimpleCommand(currentSimpleCommand);
                currentSimpleCommand = new SimpleCommand();
            } else {
                fprintf(stderr, "Error: Invalid pipe usage\n");
                currentCommand.clear();
                delete currentSimpleCommand;
                Command::_currentCommand.prompt();
                return;
            }
        }
        // Handle redirection operators
        else if (token.type == TOKEN_REDIRECT || token.type == TOKEN_APPEND ||
                 token.type == TOKEN_INPUT || token.type == TOKEN_ERROR ||
                 token.type == TOKEN_REDIRECT_AND_ERROR) {
            expectingFilename = true;
            redirectType = token.type;
        }
        // Handle background operator
        else if (token.type == TOKEN_BACKGROUND) {
            currentCommand._background = 1;
        }
        // Handle commands and arguments
        else if (token.type == TOKEN_COMMAND || token.type == TOKEN_ARGUMENT) {
            // Expand wildcards
            std::vector<std::string> expanded = expandWildcard(token.value);
            for (const auto& arg : expanded) {
                char* argument = strdup(arg.c_str());
                currentSimpleCommand->insertArgument(argument);
            }
        }
    }
    
    // Add the last simple command if it has arguments
    if (currentSimpleCommand->_numberOfArguments > 0) {
        currentCommand.insertSimpleCommand(currentSimpleCommand);
    } else {
        delete currentSimpleCommand;
    }
    
    // Execute if we have commands
    if (currentCommand._numberOfSimpleCommands > 0) {
        currentCommand.execute();
    } else {
        currentCommand.clear();
        Command::_currentCommand.prompt();
    }
}

SimpleCommand::SimpleCommand() {
    _numberOfAvailableArguments = 5;
    _numberOfArguments = 0;
    _arguments = (char**)malloc(_numberOfAvailableArguments * sizeof(char*));
}

void SimpleCommand::insertArgument(char* argument) {
    if (_numberOfAvailableArguments == _numberOfArguments + 1) {
        _numberOfAvailableArguments *= 2;
        _arguments = (char**)realloc(_arguments,
                                      _numberOfAvailableArguments * sizeof(char*));
    }
    
    _arguments[_numberOfArguments] = argument;
    _arguments[_numberOfArguments + 1] = NULL;
    
    _numberOfArguments++;
}

Command::Command() {
    _numberOfAvailableSimpleCommands = 1;
    _simpleCommands = (SimpleCommand**)
        malloc(_numberOfAvailableSimpleCommands * sizeof(SimpleCommand*));
    
    _numberOfSimpleCommands = 0;
    _outFile = 0;
    _inputFile = 0;
    _errFile = 0;
    _background = 0;
    _append = 0;
    _out_error = 0;
}

void Command::insertSimpleCommand(SimpleCommand* simpleCommand) {
    if (_numberOfAvailableSimpleCommands == _numberOfSimpleCommands) {
        _numberOfAvailableSimpleCommands *= 2;
        _simpleCommands = (SimpleCommand**)realloc(_simpleCommands,
                                                    _numberOfAvailableSimpleCommands * sizeof(SimpleCommand*));
    }
    
    _simpleCommands[_numberOfSimpleCommands] = simpleCommand;
    _numberOfSimpleCommands++;
}

void Command::clear() {
    for (int i = 0; i < _numberOfSimpleCommands; i++) {
        for (int j = 0; j < _simpleCommands[i]->_numberOfArguments; j++) {
            free(_simpleCommands[i]->_arguments[j]);
        }
        
        free(_simpleCommands[i]->_arguments);
        free(_simpleCommands[i]);
    }
    
    if (_outFile) {
        free(_outFile);
    }
    
    if (_inputFile) {
        free(_inputFile);
    }
    
    if (_errFile && !_out_error) {
        free(_errFile);
    }
    
    _numberOfSimpleCommands = 0;
    _outFile = 0;
    _inputFile = 0;
    _errFile = 0;
    _background = 0;
    _append = 0;
    _out_error = 0;
}

void Command::print() {
    printf("\n\n");
    printf("              COMMAND TABLE                \n");
    printf("\n");
    printf("  #   Simple Commands\n");
    printf("  --- ----------------------------------------------------------\n");
    
    for (int i = 0; i < _numberOfSimpleCommands; i++) {
        printf("  %-3d ", i);
        for (int j = 0; j < _simpleCommands[i]->_numberOfArguments; j++) {
            printf("\"%s\" \t", _simpleCommands[i]->_arguments[j]);
        }
        printf("\n");
    }
    
    printf("\n");
    printf("  Output       Input        Error        Err&Out       Background\n");
    printf("  ------------ ------------ ------------ ------------ ------------\n");
    printf("  %-12s %-12s %-12s %-12s %-12s\n", 
           _outFile ? _outFile : "default",
           _inputFile ? _inputFile : "default", 
           _errFile ? _errFile : "default", 
           _out_error == 1 ? "YES" : "NO",
           _background ? "YES" : "NO");
    printf("\n\n");
}

void Command::execute() {
    // Print the command table for debugging and for the background test
    print();
    
    // Check if command is empty
    if (_numberOfSimpleCommands == 0) {
        clear();
        prompt();
        return;
    }
    
    // Handle built-in commands
    if (strcmp(_simpleCommands[0]->_arguments[0], "exit") == 0) {
        printf("Good bye!!\n");
        if (logFile) {
            fclose(logFile);
        }
        exit(0);
    }
    
    if (strcmp(_simpleCommands[0]->_arguments[0], "cd") == 0) {
        const char* dir;
        if (_simpleCommands[0]->_numberOfArguments > 1) {
            dir = _simpleCommands[0]->_arguments[1];
        } else {
            dir = getenv("HOME");
            if (!dir) {
                fprintf(stderr, "cd: HOME not set\n");
                clear();
                prompt();
                return;
            }
        }
        
        printf("Changing to directory '%s'\n", dir);
        
        if (chdir(dir) != 0) {
            perror("cd");
        } else {
            char cwd[1024];
            if (getcwd(cwd, sizeof(cwd)) != nullptr) {
                printf("You are now in %s\n", cwd);
            }
        }
        clear();
        prompt();
        return;
    }
    
    // Save default file descriptors
    int defaultin = dup(0);
    int defaultout = dup(1);
    int defaulterr = dup(2);
    
    // Setup input redirection
    int fdin;
    if (_inputFile) {
        fdin = open(_inputFile, O_RDONLY);
        if (fdin < 0) {
            perror("open input file");
            clear();
            dup2(defaultin, 0);
            dup2(defaultout, 1);
            dup2(defaulterr, 2);
            close(defaultin);
            close(defaultout);
            close(defaulterr);
            prompt();
            return;
        }
    } else {
        fdin = dup(defaultin);
    }
    
    int ret;
    int fdout;
    int fderr;
    
    // Loop through all simple commands
    for (int i = 0; i < _numberOfSimpleCommands; i++) {
        // Redirect input
        dup2(fdin, 0);
        close(fdin);
        
        // Setup output redirection
        if (i == _numberOfSimpleCommands - 1) {
            // Last simple command
            if (_outFile) {
                if (_append) {
                    fdout = open(_outFile, O_WRONLY | O_CREAT | O_APPEND, 0666);
                } else {
                    fdout = open(_outFile, O_WRONLY | O_CREAT | O_TRUNC, 0666);
                }
                if (fdout < 0) {
                    perror("open output file");
                    clear();
                    dup2(defaultin, 0);
                    dup2(defaultout, 1);
                    dup2(defaulterr, 2);
                    close(defaultin);
                    close(defaultout);
                    close(defaulterr);
                    prompt();
                    return;
                }
            } else {
                fdout = dup(defaultout);
            }
            
            // Setup error redirection
            if (_errFile) {
                // Check if redirecting stderr to stdout
                if (_out_error && _outFile) {
                     fderr = dup(fdout);
                } else {
                    fderr = open(_errFile, O_WRONLY | O_CREAT | O_TRUNC, 0666);
                }
                
                if (fderr < 0) {
                    perror("open error file");
                    clear();
                    dup2(defaultin, 0);
                    dup2(defaultout, 1);
                    dup2(defaulterr, 2);
                    close(defaultin);
                    close(defaultout);
                    close(defaulterr);
                    close(fdout);
                    prompt();
                    return;
                }
            } else {
                fderr = dup(defaulterr);
            }
        } else {
            // Not last simple command - create pipe
            int fdpipe[2];
            if (pipe(fdpipe) < 0) {
                perror("pipe");
                clear();
                dup2(defaultin, 0);
                dup2(defaultout, 1);
                dup2(defaulterr, 2);
                close(defaultin);
                close(defaultout);
                close(defaulterr);
                prompt();
                return;
            }
            fdout = fdpipe[1];
            fdin = fdpipe[0];
            fderr = dup(defaulterr);
        }
        
        // Redirect output
        dup2(fdout, 1);
        close(fdout);
        
        // Redirect error
        dup2(fderr, 2);
        close(fderr);
        
        // Fork and execute
        ret = fork();
        if (ret == 0) {
            // Child process
            execvp(_simpleCommands[i]->_arguments[0], _simpleCommands[i]->_arguments);
            
            // If execvp returns, there was an error
            perror("execvp");
            exit(1);
        } else if (ret < 0) {
            perror("fork");
            clear();
            dup2(defaultin, 0);
            dup2(defaultout, 1);
            dup2(defaulterr, 2);
            close(defaultin);
            close(defaultout);
            close(defaulterr);
            prompt();
            return;
        }
    }
    
    // Restore default file descriptors
    dup2(defaultin, 0);
    dup2(defaultout, 1);
    dup2(defaulterr, 2);
    close(defaultin);
    close(defaultout);
    close(defaulterr);
    
    // Wait for last process if not background
    if (!_background) {
        // ---- START OF FIX ----
        int status;
        waitpid(ret, &status, 0); // Wait and get status
        
        // Log foreground process termination
        if (logFile) {
            time_t now = time(nullptr);
            char* timestr = ctime(&now);
            // Remove newline from ctime
            if (timestr) {
                size_t len = strlen(timestr);
                if (len > 0 && timestr[len-1] == '\n') {
                    timestr[len-1] = '\0';
                }
            }
            fprintf(logFile, "[%s] Child process %d terminated with status %d\n", 
                    timestr, ret, WEXITSTATUS(status));
            fflush(logFile);
        }
        // ---- END OF FIX ----
    }
    
    clear();
    prompt();
}

void Command::prompt() {
    printf("myshell>");
    fflush(stdout);
}

Command Command::_currentCommand;
SimpleCommand* Command::_currentSimpleCommand;

int main() {
    // Setup signal handlers
    struct sigaction sa_int, sa_chld;
    
    // Ignore SIGINT (Ctrl-C) in shell
    sa_int.sa_handler = sigint_handler;
    sigemptyset(&sa_int.sa_mask);
    sa_int.sa_flags = SA_RESTART;
    sigaction(SIGINT, &sa_int, nullptr);
    
    // Setup SIGCHLD handler for logging (for background processes)
    sa_chld.sa_handler = sigchld_handler;
    sigemptyset(&sa_chld.sa_mask);
    sa_chld.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    sigaction(SIGCHLD, &sa_chld, nullptr);
    
    // Open log file (named log.txt as expected by tests)
    logFile = fopen("log.txt", "a");
    if (!logFile) {
        fprintf(stderr, "Warning: Could not open log file\n");
    }
    
    Command::_currentCommand.prompt();
    
    std::string input;
    while (true) {
        std::getline(std::cin, input);
        
        if (std::cin.eof()) {
            printf("\nGood bye!!\n");
            if (logFile) {
                fclose(logFile);
            }
            exit(0);
        }
        
        if (input.empty()) {
            Command::_currentCommand.prompt();
            continue;
        }
        
        std::vector<Token> tokens = tokenize(input);
        parse(tokens);
    }
    
    if (logFile) {
        fclose(logFile);
    }
    
    return 0;
}