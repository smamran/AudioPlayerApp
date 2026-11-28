#include "MainWindow.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <gdiplus.h>
#include <ole2.h>
#include <shellapi.h>

int WINAPI wWinMain (HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow)
{
    if (FAILED (OleInitialize (nullptr)))
        return 1;

    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken = 0;
    if (Gdiplus::GdiplusStartup (&gdiplusToken, &gdiplusStartupInput, nullptr) != Gdiplus::Ok)
    {
        OleUninitialize();
        return 1;
    }

    int exitCode = 0;
    {
        MainWindow mainWindow (hInstance);
        if (! mainWindow.create (nCmdShow))
        {
            exitCode = 1;
        }
        else
        {
            // Support opening an audio file passed on the command line
            int argc = 0;
            if (LPWSTR* argv = CommandLineToArgvW (GetCommandLineW(), &argc))
            {
                if (argc > 1 && argv[1] != nullptr && argv[1][0] != L'\0')
                {
                    const DWORD attrs = GetFileAttributesW (argv[1]);
                    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
                        mainWindow.loadFile (argv[1]);
                }
                LocalFree (argv);
            }

            MSG msg {};
            while (GetMessageW (&msg, nullptr, 0, 0) > 0)
            {
                TranslateMessage (&msg);
                DispatchMessageW (&msg);
            }
            exitCode = static_cast<int> (msg.wParam);
        }
    }

    Gdiplus::GdiplusShutdown (gdiplusToken);
    OleUninitialize();
    return exitCode;
}
