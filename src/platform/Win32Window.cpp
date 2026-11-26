#include "platform/Win32Window.h"

Win32Window::~Win32Window()
{
	destroy();
}

bool Win32Window::create(const std::wstring& title, UINT widthIn, UINT heightIn)
{
	if (hwnd != nullptr)
	{
		return true;
	}

	hInstance = GetModuleHandleW(nullptr);
	width = widthIn;
	height = heightIn;
	closed = false;

	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof(wc);
	wc.style = CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc = Win32Window::windowProc;
	wc.hInstance = hInstance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.lpszClassName = className.c_str();

	if (!RegisterClassExW(&wc))
	{
		return false;
	}
	classRegistered = true;

	RECT rect = { 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
	AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

	hwnd = CreateWindowExW(
		0,
		className.c_str(),
		title.c_str(),
		WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT,
		CW_USEDEFAULT,
		rect.right - rect.left,
		rect.bottom - rect.top,
		nullptr,
		nullptr,
		hInstance,
		this
	);

	if (!hwnd)
	{
		destroy();
		return false;
	}

	ShowWindow(hwnd, SW_SHOWDEFAULT);
	UpdateWindow(hwnd);
	return true;
}

void Win32Window::destroy()
{
	if (hwnd != nullptr)
	{
		if (IsWindow(hwnd))
		{
			DestroyWindow(hwnd);
		}
		hwnd = nullptr;
	}

	if (classRegistered && hInstance != nullptr)
	{
		UnregisterClassW(className.c_str(), hInstance);
		classRegistered = false;
	}
}

void Win32Window::pollMessages()
{
	MSG msg = {};
	while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
	{
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
		if (msg.message == WM_QUIT)
		{
			closed = true;
		}
	}
}

void Win32Window::requestClose()
{
	closed = true;
	if (hwnd != nullptr && IsWindow(hwnd))
	{
		DestroyWindow(hwnd);
	}
}

bool Win32Window::isMinimized() const
{
	return hwnd != nullptr && IsIconic(hwnd) != FALSE;
}

void Win32Window::setMessageHandler(MessageHandler handler)
{
	messageHandler = std::move(handler);
}

void Win32Window::setShouldHandleEscape(EscapePredicate predicate)
{
	shouldHandleEscape = std::move(predicate);
}

LRESULT CALLBACK Win32Window::windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (msg == WM_CREATE)
	{
		auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
		auto* self = static_cast<Win32Window*>(cs->lpCreateParams);
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
		return 0;
	}

	auto* self = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
	if (self != nullptr)
	{
		return self->handleMessage(hwnd, msg, wParam, lParam);
	}

	return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT Win32Window::handleMessage(HWND targetHwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (messageHandler && messageHandler(targetHwnd, msg, wParam, lParam))
	{
		return 1;
	}

	switch (msg)
	{
	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE && (!shouldHandleEscape || shouldHandleEscape()))
		{
			requestClose();
			return 0;
		}
		break;
	case WM_CLOSE:
		requestClose();
		return 0;
	case WM_DESTROY:
		closed = true;
		hwnd = nullptr;
		PostQuitMessage(0);
		return 0;
	}

	return DefWindowProcW(targetHwnd, msg, wParam, lParam);
}
