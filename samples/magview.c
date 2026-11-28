/* Minimal Win32 MAG/MKI viewer. Drawing uses the packed DIB from libmag. */
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdlib.h>
#include "../mag.h"

#define ID_OPEN 100
#define ID_EXIT 101

static unsigned char *bitmap;
static int image_width;
static int image_height;
static int display_height;
static size_t bits_offset;

static void show_error(HWND window, int result)
{
    MessageBoxA(window, mag_strerror(result), "MAG Viewer", MB_OK | MB_ICONERROR);
}

/* Size the client area to the image, including the vertical pixel aspect. */
static void resize_window(HWND window)
{
    RECT rect;
    DWORD style;
    DWORD ex_style;

    SetRect(&rect, 0, 0, image_width, display_height);
    style = (DWORD)GetWindowLongW(window, GWL_STYLE);
    ex_style = (DWORD)GetWindowLongW(window, GWL_EXSTYLE);

    if (AdjustWindowRectEx(&rect, style, GetMenu(window) != NULL, ex_style)) {
        SetWindowPos(window, NULL, 0, 0,
                     rect.right - rect.left, rect.bottom - rect.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static void open_image(HWND window, const wchar_t *path)
{
    MAGIMAGE *image = NULL;
    unsigned char *new_bitmap = NULL;
    size_t size;
    int result;
    int partial = 0;

    result = mag_load_w(path, &image);
    if (result == MAG_ERR_CORRUPTED) {
        if (MessageBoxW(window, L"The image is corrupted. Try to display recoverable data?",
                        L"MAG Viewer", MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES) {
            return;
        }
        result = mag_load_ex_w(path, MAG_LOAD_RECOVER, &image);
        if (result == MAG_WARN_PARTIAL) {
            partial = 1;
            result = MAG_OK;
        }
    }
    if (result == MAG_OK) {
        result = mag_to_dib(image, NULL, 0, &size);
    }
    if (result == MAG_OK) {
        new_bitmap = (unsigned char *)malloc(size);
        if (!new_bitmap) {
            result = MAG_ERR_MEMORY;
        }
    }
    if (result == MAG_OK) {
        result = mag_to_dib(image, new_bitmap, size, &size);
    }
    if (result != MAG_OK) {
        free(new_bitmap);
        mag_free_image(image);
        show_error(window, result);
        return;
    }

    /* Replace the displayed image only after the new file has been decoded. */
    free(bitmap);
    bitmap = new_bitmap;
    image_width = (int)mag_get_width(image);
    image_height = (int)mag_get_height(image);
    bits_offset = 40 + mag_get_colors(image) * 4;
    display_height = image_height;
    if (mag_get_screen_mode(image) & MAG_MODE_200LINES) {
        display_height *= 2;
    }
    mag_free_image(image);
    if (partial) {
        SetWindowTextW(window, L"MAG Viewer - Recovered image (corrupted)");
    } else {
        SetWindowTextW(window, path);
    }
    resize_window(window);
    InvalidateRect(window, NULL, TRUE);
}

static void choose_image(HWND window)
{
    OPENFILENAMEW dialog;
    wchar_t path[32768];

    ZeroMemory(&dialog, sizeof(dialog));
    path[0] = L'\0';
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFilter = L"MAG and MAKI (*.mag;*.mki)\0*.mag;*.mki\0All files\0*.*\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = sizeof(path) / sizeof(path[0]);
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&dialog)) {
        open_image(window, path);
    } else if (CommDlgExtendedError() != 0) {
        MessageBoxW(window, L"Cannot open file dialog.", L"MAG Viewer", MB_OK | MB_ICONERROR);
    }
}

static void paint_image(HWND window)
{
    PAINTSTRUCT paint;
    RECT client;
    HDC dc;

    dc = BeginPaint(window, &paint);
    GetClientRect(window, &client);
    FillRect(dc, &client, (HBRUSH)GetStockObject(BLACK_BRUSH));

    if (bitmap) {
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchDIBits(dc, 0, 0, image_width, display_height,
                      0, 0, image_width, image_height,
                      bitmap + bits_offset, (const BITMAPINFO *)bitmap,
                      DIB_RGB_COLORS, SRCCOPY);
    }
    EndPaint(window, &paint);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case ID_OPEN:
            choose_image(window);
            return 0;
        case ID_EXIT:
            DestroyWindow(window);
            return 0;
        }
        break;
    case WM_PAINT:
        paint_image(window);
        return 0;
    case WM_DESTROY:
        free(bitmap);
        bitmap = NULL;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR command_line, int show)
{
    WNDCLASSW wc;
    HWND window;
    HMENU menu;
    HMENU file_menu;
    MSG message;
    LPWSTR *args;
    int argc;
    int result;

    (void)previous;
    (void)command_line;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"LibmagSampleViewer";
    if (!RegisterClassW(&wc)) {
        return 1;
    }
    menu = CreateMenu();
    file_menu = CreatePopupMenu();
    if (!menu || !file_menu ||
        !AppendMenuW(file_menu, MF_STRING, ID_OPEN, L"&Open...") ||
        !AppendMenuW(file_menu, MF_STRING, ID_EXIT, L"E&xit") ||
        !AppendMenuW(menu, MF_POPUP, (UINT_PTR)file_menu, L"&File")) {
        if (file_menu) {
            DestroyMenu(file_menu);
        }
        if (menu) {
            DestroyMenu(menu);
        }
        return 1;
    }
    window = CreateWindowW(wc.lpszClassName, L"MAG Viewer",
                           WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                           CW_USEDEFAULT, CW_USEDEFAULT, 800, 600,
                           NULL, menu, instance, NULL);
    if (!window) {
        DestroyMenu(menu);
        return 1;
    }
    ShowWindow(window, show);
    args = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (args) {
        if (argc > 1) {
            open_image(window, args[1]);
        }
        LocalFree(args);
    }
    while ((result = GetMessageW(&message, NULL, 0, 0)) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (result < 0) {
        DestroyWindow(window);
        return 1;
    }
    return (int)message.wParam;
}
