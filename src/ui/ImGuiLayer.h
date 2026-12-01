#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <d3d12.h>

#include <vector>

class DXRenderer;

class ImGuiLayer
{
public:
	ImGuiLayer() = default;
	~ImGuiLayer() = default;

	ImGuiLayer(const ImGuiLayer&) = delete;
	ImGuiLayer& operator=(const ImGuiLayer&) = delete;

	bool initialize(HWND hwnd, DXRenderer& renderer);
	void shutdown(DXRenderer& renderer);

	void beginFrame();
	void endFrame();

	bool wantCaptureKeyboard() const;
	bool isInitialized() const { return initialized; }

	static bool handleWindowMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

private:
	struct DescriptorHeapAllocator
	{
		ID3D12DescriptorHeap* Heap = nullptr;
		D3D12_DESCRIPTOR_HEAP_TYPE HeapType = D3D12_DESCRIPTOR_HEAP_TYPE_NUM_TYPES;
		D3D12_CPU_DESCRIPTOR_HANDLE HeapStartCpu{};
		D3D12_GPU_DESCRIPTOR_HANDLE HeapStartGpu{};
		UINT HeapHandleIncrement = 0;
		std::vector<int> FreeIndices;

		void create(ID3D12Device* device, ID3D12DescriptorHeap* heap);
		void destroy();
		void alloc(D3D12_CPU_DESCRIPTOR_HANDLE* outCpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE* outGpuHandle);
		void free(D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle);
	};

	ID3D12DescriptorHeap* srvHeap = nullptr;
	DescriptorHeapAllocator srvAllocator;
	bool initialized = false;
};
