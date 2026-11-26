#pragma once
#include <dxgi1_6.h>
#pragma comment(lib, "dxgi.lib")

#include <d3d12.h>
#pragma comment(lib, "d3d12.lib")
#include "d3dx12_default.h"
#include "d3dx12_core.h"
#include "d3dx12_root_signature.h"
#include "resources/DXResource.h"

#include <assert.h>
#include <cstdint>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "utils/CustomStopwatch.h"
#include "resources/RTVResource.h"
#include "resources/GPUReadbackHeapResource.h"
#include "resources/VertexBuffer.h"
#include "utils/Shape.h"
#include "resources/GPUDefaultHeap.h"
#include "utils/FrameData.h"
#include "resources/OutputTexture.h"
#include "resources/SBTUploadHeap.h"
#include "resources/SBTDefaultHeap.h"
#include "resources/AccelerationStructureData.h"
#include "resources/CameraBufferResource.h"
#include "scene/Scene.h"
#include "resources/LightResource.h"

#include "CompiledShaders/ConstColor.hlsl.h"
#include "CompiledShaders/ConstColorVS.hlsl.h"


MAKE_SMART_COM_POINTER(IDXGIFactory4);
MAKE_SMART_COM_POINTER(IDXGIAdapter1);
MAKE_SMART_COM_POINTER(ID3D12Device5);
MAKE_SMART_COM_POINTER(ID3D12CommandQueue);
MAKE_SMART_COM_POINTER(ID3D12CommandAllocator);
MAKE_SMART_COM_POINTER(ID3D12GraphicsCommandList4);
MAKE_SMART_COM_POINTER(ID3D12Fence);
MAKE_SMART_COM_POINTER(ID3D12Debug);
MAKE_SMART_COM_POINTER(IDXGISwapChain1);
MAKE_SMART_COM_POINTER(IDXGISwapChain3);
MAKE_SMART_COM_POINTER(ID3D12DescriptorHeap);
MAKE_SMART_COM_POINTER(ID3DBlob);
MAKE_SMART_COM_POINTER(ID3D12RootSignature);
MAKE_SMART_COM_POINTER(ID3D12PipelineState);
MAKE_SMART_COM_POINTER(ID3D12StateObject);
MAKE_SMART_COM_POINTER(ID3D12StateObjectProperties);

struct RenderedImage {
	UINT64 width = 0;
	UINT64 height = 0;
	std::vector<uint8_t> rgbaPixels; // RGBA8888 tightly packed
};

static UINT RGBA_COLOR_CHANNELS_COUNT = 4;
static inline UINT alignedSize(UINT size, UINT alignBytes);

class DXRenderer {
public: //Public Functions
	DXRenderer();
	~DXRenderer();

	/// <summary>
	/// Renders frame but REQUIRES PREPARATION with prepareForRendering() before use
	/// </summary>
	/// <param name="frameData">Frame Data for shaders</param>
	/// <param name="writeToFile">Should write output frame to a .ppm file</param>
	void renderFrame(const FrameData& frameData, bool writeToFile = false);

	/// <summary>
	/// Captures the most recently rendered frame into CPU memory (RGBA8888).
	/// </summary>
	RenderedImage captureFrame();

	/// <summary>
	/// Create the necessary DirectX infrastructure and rendering resources
	/// </summary>
	void prepareForRendering(HWND windowHandle, UINT width, UINT height, bool useRayTracing);

	/// <summary>
	/// Create the necessary DirectX infrastructure and rendering resources using the window client dimensions
	/// </summary>
	void prepareForRendering(HWND windowHandle, bool useRayTracing);

	/// <summary>
	/// Sets the path to the ray tracing HLSL shader file
	/// </summary>
	void setRayTracingShaderPath(const std::wstring& shaderPath);

	/// <summary>
	/// Returns a color based on input
	/// </summary>
	/// <param name="i">Input integer</param>
	/// <param name="out">Array to write output on</param>
	void getFrameColor(int i, float out[3]);

	/// <summary>
	/// Cleans up memory from rendering variables and pointers
	/// </summary>
	void cleanUp();

	/// <summary>
	/// Updates the camera constant buffer data
	/// </summary>
	/// <param name="cameraBuffer">Camera constant buffer data</param>
	void updateCameraBuffer(const CameraCB& cameraBuffer);

	/// <summary>
	/// Updates the vertex buffer with the scene's vertices
	/// </summary>
	void updateSceneVerticesVB(const Scene* scene);

	/// <summary>
	/// Updates the lights in the scene
	/// </summary>
	/// <param name="scene">Pointer to the scene</param>
	void updateSceneLights(const Scene* scene);

	/// <summary>
	/// Sets the background color of the renderer
	/// </summary>
	/// <param name="r">red component</param>
	/// <param name="g">green component</param>
	/// <param name="b">blue component</param>
	/// <param name="a">alpha component</param>
	void setBackgroundColor(const float& r, const float& g, const float& b, const float& a);

	using OverlayRenderCallback = std::function<void(ID3D12GraphicsCommandList*)>;

	ID3D12Device5* getDevice() const { return device.GetInterfacePtr(); }
	ID3D12CommandQueue* getCommandQueue() const { return commandQueue.GetInterfacePtr(); }
	ID3D12GraphicsCommandList4* getCommandList() const { return commandList.GetInterfacePtr(); }
	IDXGISwapChain3* getSwapChain() const { return swapChain3.GetInterfacePtr(); }
	ID3D12DescriptorHeap* getRTVHeap() const { return rtvHeap.GetInterfacePtr(); }
	D3D12_CPU_DESCRIPTOR_HANDLE getCurrentRTVHandle() const;
	UINT getBackBufferCount() const { return 2; }
	DXGI_FORMAT getBackBufferFormat() const { return DXGI_FORMAT_R8G8B8A8_UNORM; }
	UINT getRenderWidth() const { return renderWidth; }
	UINT getRenderHeight() const { return renderHeight; }

	void waitForGPU();
	void setOverlayRenderCallback(OverlayRenderCallback callback);

private: //Private Functions
	/// <summary>
	/// Create ID3D12Device, an interface for accessing the GPU for use with Direct3D API
	/// </summary>
	void createDevice();

	/// <summary>
	/// Create ID3D12CommandQueue, ID3D12CommandAllocator and ID3D12GraphicsCommandList4 for preparing and passing GPU commands
	/// </summary>
	void createCommandsManager();

	/// <summary>
	/// Create ID3D12Fence used to know when GPU commands are completed
	/// </summary>
	void createFence();

	/// <summary>
	/// Set the D3D12_RESOURCE_BARRIER that defines CPU and GPU direction of data transfer
	/// </summary>
	void setBarrier(const D3D12_RESOURCE_STATES& beforeState, const D3D12_RESOURCE_STATES& afterState);

	/// <summary>
	/// Create Source and Destination D3D12 Texture Copy Locations
	/// </summary>
	void setSourceDest(const UINT& resourceIndex);

	/// <summary>
	/// Waits for GPU to complete rendering frame
	/// </summary>
	void waitForGPURenderFrame();

	/// <summary>
	/// Writes returned from GPU rendering image to a .ppm file
	/// </summary>
	void writeImageToFile();

	/// <summary>
	/// Copies render target pixel data into a tightly packed RGBA8888 RenderedImage
	/// </summary>
	/// <param name="renderTargetData">Pointer to mapped render target data</param>
	/// <param name="width">Width of the frame</param>
	/// <param name="height">Height of the frame</param>
	/// <param name="rowPitch">Row pitch of render target data</param>
	/// <returns>Tightly packed RenderedImage</returns>
	static RenderedImage copyRenderTargetData(const void* renderTargetData, UINT64 width, UINT64 height, UINT rowPitch);

	/// <summary>
	/// Creates needed swap chain components for rendering
	/// </summary>
	void createSwapChain(HWND windowHandle, UINT width, UINT height);

	/// <summary>
	/// Executed in the beginning of renderFrame(). Resets the command allocator and lists, Sets SC buffer Present -> RT.
	/// </summary>
	void frameBegin();

	/// <summary>
	/// Executed in the end of renderFrame(). Sets buffer to RT -> Present. Closes the command list, executes the commands.
	/// Presents the frame.
	/// </summary>
	void frameEnd();

	/// <summary>
	/// Creates the render target views
	/// </summary>
	void createRTVs();

	/// <summary>
	/// Creates the root signature for shaders
	/// </summary>
	void createRootSignature();

	/// <summary>
	/// Creates the graphics pipeline state
	/// </summary>
	void createPipelineState();

	/// <summary>
	/// Creates the viewport with the output frame's size
	/// </summary>
	void createViewport(UINT width, UINT height);

	/// <summary>
	/// Creates the vertex buffer and the upload and default heap
	/// </summary>
	void createVertexBuffer();

	/// <summary>
	/// Create the 2D output texture for RT
	/// </summary>
	void createOutputTexture(UINT width, UINT height);

	/// <summary>
	/// Create a Global Root Signature for RT
	/// </summary>
	void createGlobalRootSignature();

	/// <summary>
	/// Creates a D3D12_STATE_SUBOBJECT configured as a ray-generation shader library for a Direct3D 12 raytracing state object.
	/// </summary>
	/// <returns>A D3D12_STATE_SUBOBJECT representing the ray-generation library subobject, ready to be included in a raytracing state object.</returns>
	D3D12_STATE_SUBOBJECT createRayGenLibSubObject();

	/// <summary>
	/// Creates a D3D12_STATE_SUBOBJECT configured as a miss shader library subobject for a Direct3D 12 ray-tracing state object.
	/// </summary>
	/// <returns>A D3D12_STATE_SUBOBJECT value representing the miss shader library subobject, ready to be included in a ray-tracing state object.</returns>
	D3D12_STATE_SUBOBJECT createMissShaderLibSubObject();

	/// <summary>
	/// Creates a D3D12_STATE_SUBOBJECT configured as a shadow miss shader library subobject.
	/// </summary>
	D3D12_STATE_SUBOBJECT createShadowMissShaderLibSubObject();

	/// <summary>
	/// Creates a Direct3D 12 ray tracing shader configuration subobject.
	/// </summary>
	/// <returns>A D3D12_STATE_SUBOBJECT initialized as a ray tracing shader configuration subobject, suitable for inclusion in a Direct3D 12 state object.</returns>
	D3D12_STATE_SUBOBJECT createRayTracingShaderConfigSubObject();

	/// <summary>
	/// Creates a D3D12_STATE_SUBOBJECT that represents pipeline configuration settings for a Direct3D 12 pipeline.
	/// </summary>
	/// <returns>A D3D12_STATE_SUBOBJECT configured as a pipeline configuration subobject.</returns>
	D3D12_STATE_SUBOBJECT createPipelineConfigSubObject();

	/// <summary>
	/// Creates a D3D12 state subobject that represents the global root signature.
	/// </summary>
	/// <returns>A D3D12_STATE_SUBOBJECT configured to represent the global root signature for a pipeline state.</returns>
	D3D12_STATE_SUBOBJECT createGlobalRootSignatureSubObject();

	/// <summary>
	/// Creates a D3D12_STATE_SUBOBJECT configured for a closer hit shader used in a D3D12 raytracing pipeline.
	/// </summary>
	/// <returns>A D3D12_STATE_SUBOBJECT that represents the configured closer hit shader subobject.</returns>
	D3D12_STATE_SUBOBJECT createCloserHitShaderSubObject();

	/// <summary>
	/// Creates a D3D12_STATE_SUBOBJECT configured for an any hit shader used in a D3D12 raytracing pipeline.
	/// </summary>
	/// <returns>A D3D12_STATE_SUBOBJECT that represents the configured any hit shader subobject.</returns>
	D3D12_STATE_SUBOBJECT createAnyHitShaderSubObject();

	/// <summary>
	/// Creates a D3D12_STATE_SUBOBJECT configured as a hit group subobject for a Direct3D 12 raytracing pipeline.
	/// </summary>
	/// <returns>A D3D12_STATE_SUBOBJECT representing the hit group subobject.</returns>
	D3D12_STATE_SUBOBJECT createPrimaryHitGroupSubObject();

	/// <summary>
	/// Creates a D3D12_STATE_SUBOBJECT configured as a shadow hit group subobject for a Direct3D 12 raytracing pipeline.
	/// </summary>
	/// <returns>A D3D12_STATE_SUBOBJECT representing the shadow hit group subobject.</returns>
	D3D12_STATE_SUBOBJECT createShadowHitGroupSubObject();

	/// <summary>
	/// Creates and initializes the ray tracing pipeline state used for GPU ray tracing operations.
	/// </summary>
	void createRayTracingPipelineState();

	/// <summary>
	/// Creates and initializes the shader binding table.
	/// </summary>
	void createShaderBindingTable(UINT width, UINT height);

	/// <summary>
	/// Copies shader binding table (SBT) records into the upload heap at the specified offsets.
	/// </summary>
	/// <param name="rayGenOffset">Offset (in bytes) in the upload heap where the ray-generation SBT record should be copied.</param>
	/// <param name="missOffset">Offset (in bytes) in the upload heap where the miss SBT record should be copied.</param>
	/// <param name="hitGroupOffset">Offset (in bytes) in the upload heap where the hit-group SBT record should be copied.</param>
	/// <param name="shadowHitGroupOffset">Offset (in bytes) in the upload heap where the shadow hit-group SBT record should be copied.</param>
	/// <param name="rayGenID">Pointer to the ray-generation shader record data or identifier to copy to the upload heap.</param>
	/// <param name="missID">Pointer to the miss shader record data or identifier to copy to the upload heap.</param>
	/// <param name="hitGroupID">Pointer to the hit-group shader record data or identifier to copy to the upload heap.</param>
	/// <param name="shadowHitGroupID">Pointer to the shadow hit-group shader record data or identifier to copy to the upload heap.</param>
	void copySBTDataToUploadHeap(const UINT rayGenOffset, const UINT missOffset, const UINT shadowMissOffset, const UINT hitGroupOffset, const UINT shadowHitGroupOffset, void* rayGenID, void* missID, void* shadowMissID, void* hitGroupID, void* shadowHitGroupID);

	/// <summary>
	/// Copies SBT (Shader Binding Table) data to the default heap.
	/// </summary>
	void copySBTDataToDefaultHeap();

	/// <summary>
	/// Prepares a dispatch-rays descriptor using shader-table offsets and record size for a specific frame.
	/// </summary>
	void prepareDispatchRaysDesc(UINT recordSize, UINT rayGenOffset, UINT missOffset, UINT hitGroupOffset, UINT width, UINT height);

	/// <summary>
	/// Prepares DirectX for Ray Tracing
	/// </summary>
	void prepareForRayTracing(UINT width, UINT height);

	/// <summary>
	/// Prepares DirectX for Rasterization
	/// </summary>
	void prepareForRasterization(UINT width, UINT height);

	/// <summary>
	/// Describes the ray tracing geometry triangles.
	/// </summary>
	void describeTriangles();

	/// <summary>
	/// Prepares acceleration structures.
	/// </summary>
	void prepareAccelerationStructures();

	/// <summary>
	/// Builds the Bottom Level Acceleration Structure (BLAS) for ray tracing.
	/// </summary>
	void buildBLAS();

	/// <summary>
	/// Builds the Top Level Acceleration Structure (TLAS) for ray tracing.
	/// </summary>
	void buildTLAS();

	/// <summary>
	/// Creates and initializes descriptor objects for ray-tracing acceleration structures used by the renderer.
	/// </summary>
	void createDescriptorsForRTAccelerationStructures();

	/// <summary>
	/// Initializes scene-related variables to their default or starting values.
	/// </summary>
	void intializeSceneVariables();

	/// <summary>
	/// Checks whether ray tracing is supported on the current system or environment.
	/// </summary>
	void checkRayTracingSupport();

private:
	IDXGIFactory4Ptr dxgiFactory = nullptr; //COM Pointer to the DXGI Factory
	IDXGIAdapter1Ptr adapter = nullptr; //COM Pointer to the used for rendering adapter
	ID3D12Device5Ptr device = nullptr; //COM Pointer to the used for rendering device

	ID3D12CommandQueuePtr commandQueue = nullptr; //COM Pointer to the command queue
	ID3D12CommandAllocatorPtr commandAllocator = nullptr; //COM Pointer to the frame command allocator
	ID3D12GraphicsCommandList4Ptr commandList = nullptr; //COM Pointer to the command list

	ID3D12FencePtr frameFence = nullptr; //COM Pointer to the frame fence used to sync CPU and GPU
	HANDLE frameEventHandle = nullptr; //Handle for the frame fence event

	D3D12_CPU_DESCRIPTOR_HANDLE CPUDescriptorHandle = {}; //Handle for the CPU descriptor

	RTVResource RTResource; //Render target resource
	GPUReadbackHeapResource ReadbackResource; //GPU readback heap resource
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT placedFootprint = {}; //D3D12 placed footprint

	D3D12_RESOURCE_BARRIER barrier = {}; //Resource barrier
	D3D12_TEXTURE_COPY_LOCATION source = {}; //Copy location source
	D3D12_TEXTURE_COPY_LOCATION destination = {}; //Copy location destination

	UINT64 renderFrameFenceValue = 0; //Current render frame fence value

	std::unique_ptr<VertexBuffer> vertexBuffer; //Vertex buffer resource
	IDXGISwapChain3Ptr swapChain3; //COM Pointer to the swap chain (3)
	HWND rtvHandle = nullptr; //Handle to the render target view window
	UINT renderWidth = 0;
	UINT renderHeight = 0;
	UINT currentSwapChainBackBufferIndex = 1; //Current swap chain back buffer index
	ID3D12ResourcePtr backBuffer = nullptr; //COM Pointer to the back buffer
	UINT rtvDescriptorSize = 0; //Render target view descriptor size
	ID3D12DescriptorHeapPtr rtvHeap = nullptr; //COM Pointer to the render target view heap

	ID3D12RootSignaturePtr rootSignature; //COM pointer to the root signature
	ID3D12PipelineStatePtr pipelineState; //COM pointer to the pipeline state
	D3D12_VIEWPORT viewport = {}; //Viewport
	D3D12_RECT scissorRect = {}; //Viewport scissor rect
	std::unique_ptr<GPUDefaultHeap> gpuDefaultHeap; //Default heap for vertices on the GPU

	unsigned int frameIdx = 0; //Current frame index
	bool triangleDirection = false; //Direction of movement for the triangle

	std::unique_ptr<OutputTexture> outputTexture; //2D output texture for RT
	D3D12_RESOURCE_STATES outputTextureState = D3D12_RESOURCE_STATE_COMMON;

	ID3D12DescriptorHeapPtr UAVDescHeapHandle; //Descriptor heap handle for Unordered Access View

	ID3D12RootSignaturePtr globalRootSignature; //Global root signature for RT

	std::wstring rayTracingShaderPath = L"ray_tracing_shader.hlsl";

	ID3DBlobPtr rayGenBlob; //Blob for the ray generation shader
	D3D12_EXPORT_DESC rayGenExportDesc = {}; //Export description for the ray generation shader
	D3D12_DXIL_LIBRARY_DESC rayGenLibDesc = {}; //DXIL library description for the ray generation shader

	ID3DBlobPtr missShaderBlob; //Blob for the miss shader
	D3D12_EXPORT_DESC missShaderExportDesc = {}; //Export description for the miss shader
	D3D12_DXIL_LIBRARY_DESC missShaderLibDesc = {}; //DXIL library description for the miss shader

	ID3DBlobPtr shadowMissShaderBlob; //Blob for the shadow miss shader
	D3D12_EXPORT_DESC shadowMissShaderExportDesc = {}; //Export description for the shadow miss shader
	D3D12_DXIL_LIBRARY_DESC shadowMissShaderLibDesc = {}; //DXIL library description for the shadow miss shader

	ID3DBlobPtr closestHitShaderBlob; //Blob for the closest hit shader
	D3D12_EXPORT_DESC closestHitShaderExportDesc = {}; //Export description for the closest hit shader
	D3D12_DXIL_LIBRARY_DESC closestHitShaderLibDesc = {}; //DXIL library description for the closest hit shader

	ID3DBlobPtr anyHitShaderBlob; //Blob for the any hit shader
	D3D12_EXPORT_DESC anyHitShaderExportDesc = {}; //Export description for the any hit shader
	D3D12_DXIL_LIBRARY_DESC anyHitShaderLibDesc = {}; //DXIL library description for the any hit shader

	D3D12_HIT_GROUP_DESC PrimaryHitGroupDesc = {}; //Primary Hit group description
	D3D12_HIT_GROUP_DESC ShadowHitGroupDesc = {}; //Shadow Hit group description

	D3D12_RAYTRACING_SHADER_CONFIG rayTracingShaderConfig = {}; //Ray tracing shader config
	D3D12_RAYTRACING_PIPELINE_CONFIG rayTracingPipelineConfig = {}; //Ray tracing pipeline config
	D3D12_GLOBAL_ROOT_SIGNATURE globalRootSignatureDesc = {}; //Global root signature description

	ID3D12StateObjectPtr rtStateObject; //COM Pointer to the ray tracing state object

	ID3D12StateObjectPropertiesPtr rtStateObjectProps; //COM Pointer to the ray tracing state object properties
	std::unique_ptr<SBTUploadHeap> sbtUploadHeap; //Shader binding table upload heap
	std::unique_ptr<SBTDefaultHeap> sbtDefaultHeap; //Shader binding table default heap
	D3D12_DISPATCH_RAYS_DESC dispatchRaysDesc = {}; //Dispatch rays descriptor

	D3D12_RAYTRACING_GEOMETRY_DESC geometryDesc = {}; //Ray tracing geometry description
	std::unique_ptr<AccelerationStructureData> BLASdestAccelerationStructureData; //BLAS Destination acceleration structure data
	std::unique_ptr<AccelerationStructureData> BLASscratchAccelerationStructureData; //BLAS Scratch acceleration structure data

	std::unique_ptr<AccelerationStructureData> TLASdestAccelerationStructureData; //TLAS Destination acceleration structure data
	std::unique_ptr<AccelerationStructureData> TLASscratchAccelerationStructureData; //TLAS Scratch acceleration structure data
	ID3D12ResourcePtr instanceDescBuffer; //Instance description buffer
	ID3D12DescriptorHeapPtr accelerationStructureDescHeap; //Descriptor heap for acceleration structures

	ID3D12DescriptorHeapPtr rtDescriptorHeap; //Descriptor heap for ray tracing

	bool isUsingRayTracing = false; //Whether ray tracing is being used or rasterization

private: //Scene variables
	std::unique_ptr<CameraBufferResource> cameraBuffer; //Camera buffer resource
	std::unique_ptr<LightResource> lightBufferResource; //Light buffer resource
	FLOAT clearColor[4] = { 0.0f, 0.2f, 0.4f, 1.0f }; //Clear color for the render target
	OverlayRenderCallback overlayRenderCallback;
};
