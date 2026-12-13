#include <windows.h>
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include "common.h"

using namespace std;

struct RecordLock
{
    CRITICAL_SECTION csReaders;
    HANDLE hFree;
    int readers;
};

string fileName;
map<int, int> position;
RecordLock* locks;
CRITICAL_SECTION csOutput;

void Log(const string& text)
{
    EnterCriticalSection(&csOutput);
    cout << text << endl;
    LeaveCriticalSection(&csOutput);
}

void InitLock(RecordLock& lock)
{
    InitializeCriticalSection(&lock.csReaders);
    lock.hFree = CreateEvent(NULL, FALSE, TRUE, NULL);
    lock.readers = 0;
}

void DestroyLock(RecordLock& lock)
{
    DeleteCriticalSection(&lock.csReaders);
    CloseHandle(lock.hFree);
}

void StartRead(RecordLock& lock)
{
    EnterCriticalSection(&lock.csReaders);
    if (++lock.readers == 1)
        WaitForSingleObject(lock.hFree, INFINITE);
    LeaveCriticalSection(&lock.csReaders);
}

void EndRead(RecordLock& lock)
{
    EnterCriticalSection(&lock.csReaders);
    if (--lock.readers == 0)
        SetEvent(lock.hFree);
    LeaveCriticalSection(&lock.csReaders);
}

void StartWrite(RecordLock& lock)
{
    WaitForSingleObject(lock.hFree, INFINITE);
}

void EndWrite(RecordLock& lock)
{
    SetEvent(lock.hFree);
}

void Release(int index, bool writing)
{
    if (writing)
        EndWrite(locks[index]);
    else
        EndRead(locks[index]);
}

bool ReadRecord(int index, employee& e)
{
    ifstream in(fileName, ios::binary);
    in.seekg(index * sizeof(employee));
    in.read((char*)&e, sizeof(e));
    return !in.fail();
}

bool WriteRecord(int index, const employee& e)
{
    fstream out(fileName, ios::binary | ios::in | ios::out);
    out.seekp(index * sizeof(employee));
    out.write((const char*)&e, sizeof(e));
    out.flush();
    return !out.fail();
}

void PrintFile()
{
    ifstream in(fileName, ios::binary);
    employee e;
    while (in.read((char*)&e, sizeof(e)))
        cout << e.num << "\t" << e.name << "\t" << e.hours << endl;
}

void Serve(HANDLE hPipe)
{
    int held = -1;
    int heldId = 0;
    bool writing = false;
    Request req;

    while (RecvAll(hPipe, &req, sizeof(req)) && req.cmd != CMD_EXIT)
    {
        Response resp = {};
        resp.status = ST_OK;

        if ((req.cmd == CMD_READ || req.cmd == CMD_MODIFY) && held == -1)
        {
            map<int, int>::iterator it = position.find(req.id);
            if (it == position.end())
            {
                resp.status = ST_NOT_FOUND;
            }
            else
            {
                held = it->second;
                heldId = req.id;
                writing = (req.cmd == CMD_MODIFY);
                Log(string(writing ? "Modify" : "Read") + " request, id " + to_string(heldId));

                if (writing)
                    StartWrite(locks[held]);
                else
                    StartRead(locks[held]);

                if (!ReadRecord(held, resp.emp))
                {
                    resp.status = ST_BAD_REQUEST;
                    Release(held, writing);
                    held = -1;
                    writing = false;
                }
            }
        }
        else if (req.cmd == CMD_WRITE && held != -1 && writing)
        {
            req.emp.num = heldId;
            req.emp.name[sizeof(req.emp.name) - 1] = '\0';
            if (!WriteRecord(held, req.emp))
                resp.status = ST_BAD_REQUEST;
        }
        else if (req.cmd == CMD_RELEASE && held != -1)
        {
            Release(held, writing);
            Log("Access to id " + to_string(heldId) + " finished");
            held = -1;
            writing = false;
        }
        else
        {
            resp.status = ST_BAD_REQUEST;
        }

        if (!SendAll(hPipe, &resp, sizeof(resp)))
            break;
    }

    if (held != -1)
        Release(held, writing);
    Log("Client disconnected");
}

DWORD WINAPI ClientThread(LPVOID param)
{
    HANDLE hPipe = (HANDLE)param;

    if (ConnectNamedPipe(hPipe, NULL) || GetLastError() == ERROR_PIPE_CONNECTED)
        Serve(hPipe);

    DisconnectNamedPipe(hPipe);
    CloseHandle(hPipe);
    return 0;
}

void RunLocal()
{
    int count = ReadInt("Number of clients (1-" + to_string(MAXIMUM_WAIT_OBJECTS) + "): ",
        1, MAXIMUM_WAIT_OBJECTS);

    vector<HANDLE> threads;
    for (int i = 0; i < count; i++)
    {
        HANDLE hPipe = CreateNamedPipeA(
            PIPE_NAME,
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
            count,
            sizeof(Response),
            sizeof(Request),
            0,
            NULL);
        if (hPipe == INVALID_HANDLE_VALUE)
        {
            PrintError("CreateNamedPipe");
            break;
        }

        HANDLE hThread = CreateThread(NULL, 0, ClientThread, hPipe, 0, NULL);
        if (hThread == NULL)
        {
            PrintError("CreateThread");
            CloseHandle(hPipe);
            break;
        }
        threads.push_back(hThread);
    }

    if (threads.empty())
        return;

    vector<HANDLE> processes;
    for (size_t i = 0; i < threads.size(); i++)
    {
        char cmdLine[64];
        sprintf_s(cmdLine, sizeof(cmdLine), "Client.exe 1 %lu", GetCurrentProcessId());
        STARTUPINFOA si = { sizeof(si) };
        PROCESS_INFORMATION pi;

        if (!CreateProcessA(NULL, cmdLine, NULL, NULL, FALSE,
            CREATE_NEW_CONSOLE, NULL, NULL, &si, &pi))
        {
            PrintError("CreateProcess");
            continue;
        }
        CloseHandle(pi.hThread);
        processes.push_back(pi.hProcess);
    }

    if (!processes.empty())
        WaitForMultipleObjects((DWORD)processes.size(), processes.data(), TRUE, INFINITE);

    while (WaitForMultipleObjects((DWORD)threads.size(), threads.data(), TRUE, 500) == WAIT_TIMEOUT)
    {
        HANDLE hDummy = CreateFileA(PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0, NULL,
            OPEN_EXISTING, 0, NULL);
        if (hDummy != INVALID_HANDLE_VALUE)
            CloseHandle(hDummy);
    }

    for (size_t i = 0; i < processes.size(); i++)
        CloseHandle(processes[i]);
    for (size_t i = 0; i < threads.size(); i++)
        CloseHandle(threads[i]);
}

void RunVm()
{
    cout << "Waiting for the pipe " << VM_PIPE_NAME << " (start the virtual machine)" << endl;

    HANDLE hPipe;
    while ((hPipe = CreateFileA(VM_PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0, NULL,
        OPEN_EXISTING, 0, NULL)) == INVALID_HANDLE_VALUE)
    {
        DWORD error = GetLastError();
        if (error == ERROR_PIPE_BUSY)
        {
            WaitNamedPipeA(VM_PIPE_NAME, 2000);
        }
        else if (error == ERROR_FILE_NOT_FOUND)
        {
            Sleep(1000);
        }
        else
        {
            PrintError("CreateFile", error);
            return;
        }
    }

    cout << "Connected, waiting for the client in the virtual machine" << endl;
    Serve(hPipe);
    CloseHandle(hPipe);
}

int main()
{
    InitializeCriticalSection(&csOutput);

    fileName = ReadText("File name: ", 100);
    int n = ReadInt("Number of employees (1-1000): ", 1, 1000);

    ofstream out(fileName, ios::binary);
    if (!out)
    {
        cout << "Cannot create the file " << fileName << endl;
        system("pause");
        return 1;
    }

    for (int i = 0; i < n; i++)
    {
        employee e = {};

        cout << "Employee " << i + 1 << endl;
        e.num = ReadInt("ID: ", 1, 1000000);
        while (position.count(e.num))
            e.num = ReadInt("This ID is already used, enter another one: ", 1, 1000000);

        string name = ReadText("Name (up to 9 characters): ", 9);
        strncpy_s(e.name, sizeof(e.name), name.c_str(), _TRUNCATE);
        e.hours = ReadDouble("Hours: ", 0, 10000);

        position[e.num] = i;
        out.write((const char*)&e, sizeof(e));
    }
    out.close();

    cout << endl << "File:" << endl;
    PrintFile();

    locks = new RecordLock[n];
    for (int i = 0; i < n; i++)
        InitLock(locks[i]);

    cout << endl << "1 - clients on this computer" << endl;
    cout << "2 - client in the virtual machine" << endl;
    int mode = ReadInt("> ", 1, 2);

    if (mode == 1)
        RunLocal();
    else
        RunVm();

    cout << endl << "Modified file:" << endl;
    PrintFile();

    for (int i = 0; i < n; i++)
        DestroyLock(locks[i]);
    delete[] locks;
    DeleteCriticalSection(&csOutput);

    PressEnter("\nPress Enter to exit: ");
    return 0;
}