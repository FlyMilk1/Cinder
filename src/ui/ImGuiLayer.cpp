#include "ui/ImGuiLayer.h"

#include "HeliosRender.h"
#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

void ImGuiLayer::DescriptorHeapAllocator::create(ID3D12Device* device, ID3D12DescriptorHeap* heap)
{
	IM_ASSERT(Heap == nullptr && FreeIndices.empty());
	Heap = heap;
	const D3D12_DESCRIPTOR_HEAP_DESC desc = heap->GetDesc();
	HeapType = desc.Type;
	HeapStartCpu = Heap->GetCPUDescriptorHandleForHeapStart();
	HeapStartGpu = Heap->GetGPUDescriptorHandleForHeapStart();
	HeapHandleIncrement = device->GetDescriptorHandleIncrementSize(HeapType);
	FreeIndices.reserve(desc.NumDescriptors);
	for (int n = static_cast<int>(desc.NumDescriptors); n > 0; --n)
	{
		FreeIndices.push_back(n - 1);
	}
}

void ImGuiLayer::DescriptorHeapAllocator::destroy()
{
	Heap = nullptr;
	FreeIndices.clear();
}

void ImGuiLayer::DescriptorHeapAllocator::alloc(D3D12_CPU_DESCRIPTOR_HANDLE* outCpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE* outGpuHandle)
{
	IM_ASSERT(!FreeIndices.empty());
	const int idx = FreeIndices.back();
	FreeIndices.pop_back();
	outCpuHandle->ptr = HeapStartCpu.ptr + static_cast<SIZE_T>(idx) * HeapHandleIncrement;
	outGpuHandle->ptr = HeapStartGpu.ptr + static_cast<UINT64>(idx) * HeapHandleIncrement;
}

void ImGuiLayer::DescriptorHeapAllocator::free(D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle)
{
	const int cpuIdx = static_cast<int>((cpuHandle.ptr - HeapStartCpu.ptr) / HeapHandleIncrement);
	const int gpuIdx = static_cast<int>((gpuHandle.ptr - HeapStartGpu.ptr) / HeapHandleIncrement);
	IM_ASSERT(cpuIdx == gpuIdx);
	FreeIndices.push_back(cpuIdx);
}

bool ImGuiLayer::initialize(HWND hwnd, DXRenderer& renderer)
{
	if (initialized)
	{
		return true;
	}

	ID3D12Device5* device = renderer.getDevice();
	ID3D12CommandQueue* commandQueue = renderer.getCommandQueue();
	if (!device || !commandQueue)
	{
		return false;
	}

	constexpr UINT kSrvHeapSize = 64;
	D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc = {};
	srvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	srvHeapDesc.NumDescriptors = kSrvHeapSize;
	srvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;

	if (FAILED(device->CreateDescriptorHeap(&srvHeapDesc, IID_PPV_ARGS(&srvHeap))) || !srvHeap)
	{
		return false;
	}

	srvAllocator.create(device, srvHeap);

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	ImGui::StyleColorsDark();

	if (!ImGui_ImplWin32_Init(hwnd))
	{
		ImGui::DestroyContext();
		srvAllocator.destroy();
		srvHeap->Release();
		srvHeap = nullptr;
		return false;
	}

	ImGui_ImplDX12_InitInfo initInfo = {};
	initInfo.Device = device;
	initInfo.CommandQueue = commandQueue;
	initInfo.NumFramesInFlight = static_cast<int>(renderer.getBackBufferCount());
	initInfo.RTVFormat = renderer.getBackBufferFormat();
	initInfo.DSVFormat = DXGI_FORMAT_UNKNOWN;
	initInfo.UserData = &srvAllocator;
	initInfo.SrvDescriptorHeap = srvHeap;
	initInfo.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* outCpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE* outGpuHandle)
	{
		static_cast<DescriptorHeapAllocator*>(info->UserData)->alloc(outCpuHandle, outGpuHandle);
	};
	initInfo.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle)
	{
		static_cast<DescriptorHeapAllocator*>(info->UserData)->free(cpuHandle, gpuHandle);
	};

	if (!ImGui_ImplDX12_Init(&initInfo))
	{
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		srvAllocator.destroy();
		srvHeap->Release();
		srvHeap = nullptr;
		return false;
	}

	ID3D12DescriptorHeap* heap = srvHeap;
	renderer.setOverlayRenderCallback([heap](ID3D12GraphicsCommandList* cmdList)
	{
		ID3D12DescriptorHeap* heaps[] = { heap };
		cmdList->SetDescriptorHeaps(1, heaps);
		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), cmdList);
	});

	initialized = true;
	return true;
}

void ImGuiLayer::shutdown(DXRenderer& renderer)
{
	if (!initialized)
	{
		return;
	}

	renderer.waitForGPU();
	renderer.setOverlayRenderCallback(nullptr);

	ImGui_ImplDX12_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();

	srvAllocator.destroy();
	if (srvHeap != nullptr)
	{
		srvHeap->Release();
		srvHeap = nullptr;
	}

	initialized = false;
}

void ImGuiLayer::beginFrame()
{
	ImGui_ImplDX12_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
}

void ImGuiLayer::endFrame()
{
	ImGui::Render();
}

bool ImGuiLayer::wantCaptureKeyboard() const
{
	return initialized && ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureKeyboard;
}

bool ImGuiLayer::handleWindowMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (ImGui::GetCurrentContext() == nullptr)
	{
		return false;
	}
	return ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam) != 0;
}
