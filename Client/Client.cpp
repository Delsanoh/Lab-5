#include <windows.h>
#include <iostream>
#include <string>
#include "common.h"

using namespace std;

DWORD responseTimeout = INFINITE;

bool Exchange(HANDLE h, const Request& req, Response& resp)
{
    return SendAll(h, &req, sizeof(req)) && RecvAll(h, &resp, sizeof(resp), responseTimeout);
}

DWORD WINAPI WatchServer(LPVOID param)
{
    WaitForSingleObject((HANDLE)param, INFINITE);
    ExitProcess(1);
    return 0;
}

bool Access(HANDLE h, int cmd)
{
    Request req = { cmd };
    Response resp = {};

    req.id = ReadInt("Employee ID: ", 1, 1000000);
    cout << "Waiting for access..." << endl;
    if (!Exchange(h, req, resp))
        return false;

    if (resp.status != ST_OK)
    {
        cout << (resp.status == ST_NOT_FOUND ? "Employee not found" : "The server refused the request")
            << endl;
        return true;
    }
    cout << "ID: " << resp.emp.num << ", name: " << resp.emp.name
        << ", hours: " << resp.emp.hours << endl;

    if (cmd == CMD_MODIFY)
    {
        Request update = { CMD_WRITE, req.id, resp.emp };

        string name = ReadText("New name (up to 9 characters): ", 9);
        strncpy_s(update.emp.name, sizeof(update.emp.name), name.c_str(), _TRUNCATE);
        update.emp.hours = ReadDouble("New hours: ", 0, 10000);

        PressEnter("Press Enter to send the record: ");
        if (!Exchange(h, update, resp))
            return false;
        if (resp.status != ST_OK)
            cout << "The record was not accepted" << endl;
    }

    PressEnter("Press Enter to finish access: ");
    Request finish = { CMD_RELEASE };
    return Exchange(h, finish, resp);
}

HANDLE OpenLocalPipe()
{
    HANDLE hPipe;
    while ((hPipe = CreateFileA(PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0, NULL,
        OPEN_EXISTING, 0, NULL)) == INVALID_HANDLE_VALUE)
    {
        if (GetLastError() != ERROR_PIPE_BUSY || !WaitNamedPipeA(PIPE_NAME, 5000))
        {
            PrintError("Connection with the pipe");
            return INVALID_HANDLE_VALUE;
        }
    }

    DWORD readMode = PIPE_READMODE_MESSAGE;
    if (!SetNamedPipeHandleState(hPipe, &readMode, NULL, NULL))
    {
        PrintError("SetNamedPipeHandleState");
        CloseHandle(hPipe);
        return INVALID_HANDLE_VALUE;
    }

    responseTimeout = INFINITE;
    return hPipe;
}

HANDLE OpenComPort()
{
    HANDLE hCom = CreateFileA(COM_PORT_NAME, GENERIC_READ | GENERIC_WRITE, 0, NULL,
        OPEN_EXISTING, 0, NULL);
    if (hCom == INVALID_HANDLE_VALUE)
    {
        PrintError("Opening the COM port");
        return INVALID_HANDLE_VALUE;
    }

    DCB dcb = { sizeof(DCB) };
    GetCommState(hCom, &dcb);
    dcb.BaudRate = CBR_115200;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fNull = FALSE;
    dcb.fAbortOnError = FALSE;

    COMMTIMEOUTS timeouts = { MAXDWORD, MAXDWORD, 500, 0, 2000 };

    if (!SetCommState(hCom, &dcb) || !SetCommTimeouts(hCom, &timeouts))
    {
        PrintError("Setting up the COM port");
        CloseHandle(hCom);
        return INVALID_HANDLE_VALUE;
    }

    PurgeComm(hCom, PURGE_RXCLEAR | PURGE_TXCLEAR);
    responseTimeout = 10000;
    return hCom;
}

int main(int argc, char* argv[])
{
    int mode = 0;
    if (argc > 1)
        mode = atoi(argv[1]);
    if (mode != 1 && mode != 2)
    {
        cout << "1 - local named pipe" << endl << "2 - COM port" << endl;
        mode = ReadInt("> ", 1, 2);
    }

    if (mode == 1 && argc > 2)
    {
        HANDLE hServer = OpenProcess(SYNCHRONIZE, FALSE, atoi(argv[2]));
        if (hServer != NULL)
            CreateThread(NULL, 0, WatchServer, hServer, 0, NULL);
    }

    HANDLE h = (mode == 1) ? OpenLocalPipe() : OpenComPort();
    if (h == INVALID_HANDLE_VALUE)
    {
        system("pause");
        return 1;
    }

    int choice;
    bool connected = true;
    do
    {
        cout << endl << "1 - modify record" << endl << "2 - read record" << endl
            << "0 - exit" << endl;
        choice = ReadInt("> ", 0, 2);
        if (choice == 1)
            connected = Access(h, CMD_MODIFY);
        else if (choice == 2)
            connected = Access(h, CMD_READ);
    } while (choice != 0 && connected);

    if (connected)
    {
        Request bye = { CMD_EXIT };
        SendAll(h, &bye, sizeof(bye));
        if (mode == 2)
            FlushFileBuffers(h);
    }
    else
    {
        cout << "Connection with the server is lost" << endl;
        system("pause");
    }

    CloseHandle(h);
    return 0;
}