#pragma once
#include <windows.h>
#include <cstdlib>
#include <iostream>
#include <string>

#define PIPE_NAME "\\\\.\\pipe\\employee_pipe"
#define VM_PIPE_NAME "\\\\.\\pipe\\lab5_com"
#define COM_PORT_NAME "\\\\.\\COM1"

struct employee
{
    int num;
    char name[10];
    double hours;
};

enum { CMD_READ = 1, CMD_MODIFY, CMD_WRITE, CMD_RELEASE, CMD_EXIT };
enum { ST_OK, ST_NOT_FOUND, ST_BAD_REQUEST };

struct Request
{
    int cmd;
    int id;
    employee emp;
};

struct Response
{
    int status;
    employee emp;
};

inline void PrintError(const char* what, DWORD error = GetLastError())
{
    std::cerr << what << " failed, error " << error << std::endl;
}

inline bool SendAll(HANDLE h, const void* data, DWORD size)
{
    const char* p = (const char*)data;
    DWORD written;
    while (size > 0)
    {
        if (!WriteFile(h, p, size, &written, NULL) || written == 0)
            return false;
        p += written;
        size -= written;
    }
    return true;
}

inline bool RecvAll(HANDLE h, void* data, DWORD size, DWORD timeout = INFINITE)
{
    char* p = (char*)data;
    DWORD received = 0;
    DWORD read;
    DWORD start = GetTickCount();
    while (received < size)
    {
        if (!ReadFile(h, p + received, size - received, &read, NULL))
            return false;
        received += read;
        if (received < size && timeout != INFINITE && GetTickCount() - start >= timeout)
            return false;
    }
    return true;
}

inline int ReadInt(const std::string& prompt, int low, int high)
{
    std::string line;
    for (;;)
    {
        std::cout << prompt;
        if (!std::getline(std::cin, line))
            std::exit(1);

        char* end;
        long value = strtol(line.c_str(), &end, 10);
        while (*end == ' ')
            end++;
        if (end != line.c_str() && *end == '\0' && value >= low && value <= high)
            return (int)value;

        std::cout << "Enter an integer from " << low << " to " << high << std::endl;
    }
}

inline double ReadDouble(const std::string& prompt, double low, double high)
{
    std::string line;
    for (;;)
    {
        std::cout << prompt;
        if (!std::getline(std::cin, line))
            std::exit(1);

        char* end;
        double value = strtod(line.c_str(), &end);
        while (*end == ' ')
            end++;
        if (end != line.c_str() && *end == '\0' && value >= low && value <= high)
            return value;

        std::cout << "Enter a number from " << low << " to " << high
            << " (use a dot as the separator)" << std::endl;
    }
}

inline std::string ReadText(const std::string& prompt, size_t maxLength)
{
    std::string line;
    for (;;)
    {
        std::cout << prompt;
        if (!std::getline(std::cin, line))
            std::exit(1);

        if (line.find_first_not_of(" \t") != std::string::npos && line.size() <= maxLength)
            return line;

        std::cout << "Enter from 1 to " << maxLength << " characters" << std::endl;
    }
}

inline void PressEnter(const char* text)
{
    std::string line;
    std::cout << text;
    std::getline(std::cin, line);
}