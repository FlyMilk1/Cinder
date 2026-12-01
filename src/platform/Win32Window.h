#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <functional>
#include <string>

class Win32Window
{
public:
	using MessageHandler = std::function<bool(HWND, UINT, WPARAM, LPARAM)>;
	using EscapePredicate = std::function<bool()>;

	Win32Window() = default;
	~Win32Window();

	Win32Window(const Win32Window&) = delete;
	Win32Window& operator=(const Win32Window&) = delete;

	bool create(const std::wstring& title, UINT width, UINT height);
	void destroy();

	void pollMessages();
	void requestClose();

	bool isMinimized() const;
	bool shouldClose() const { return closed; }
	HWND getHandle() const { return hwnd; }
	UINT getWidth() const { return width; }
	UINT getHeight() const { return height; }

	void setMessageHandler(MessageHandler handler);
	void setShouldHandleEscape(EscapePredicate predicate);

private:
	static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
	LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

private:
	HWND hwnd = nullptr;
	HINSTANCE hInstance = nullptr;
	std::wstring className = L"CinderMainWindowClass";
	bool classRegistered = false;
	bool closed = false;
	UINT width = 0;
	UINT height = 0;
	MessageHandler messageHandler;
	EscapePredicate shouldHandleEscape;
};
