#include "resources/LightResource.h"
#include <cstring>

LightResource::LightResource(ID3D12Device* device) : device(device)
{
    bufferCapacity = 1;
    PointLight dummyLight{ {0.0f, 0.0f, 0.0f}, 0.0f };

    heapProperties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
    resourceDesc = CD3DX12_RESOURCE_DESC::Buffer(bufferCapacity * sizeof(PointLight));

    HRESULT hr = this->device->CreateCommittedResource(
        &heapProperties,
        D3D12_HEAP_FLAG_NONE,
        &resourceDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(&d3d12Resource)
    );
    assert(SUCCEEDED(hr));

    void* pLightPositionsData = nullptr;
    hr = d3d12Resource->Map(0, nullptr, &pLightPositionsData);
    assert(SUCCEEDED(hr));
    std::memcpy(pLightPositionsData, &dummyLight, sizeof(PointLight));
    d3d12Resource->Unmap(0, nullptr);
}

void LightResource::updateLights(const std::vector<PointLight>& newLights)
{
    this->pointLights = newLights;

    std::vector<PointLight> uploadData = this->pointLights;
    if (uploadData.empty())
    {
        uploadData.push_back(PointLight{ {0.0f, 0.0f, 0.0f}, 0.0f });
    }

    if (uploadData.size() > bufferCapacity)
    {
        bufferCapacity = uploadData.size();
        heapProperties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
        resourceDesc = CD3DX12_RESOURCE_DESC::Buffer(bufferCapacity * sizeof(PointLight));

        d3d12Resource = nullptr;
        HRESULT hr = device->CreateCommittedResource(
            &heapProperties,
            D3D12_HEAP_FLAG_NONE,
            &resourceDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(&d3d12Resource)
        );
        assert(SUCCEEDED(hr));
    }

    void* pLightPositionsData = nullptr;
    HRESULT hr = d3d12Resource->Map(0, nullptr, &pLightPositionsData);
    assert(SUCCEEDED(hr));
    std::memcpy(pLightPositionsData, uploadData.data(), uploadData.size() * sizeof(PointLight));
    d3d12Resource->Unmap(0, nullptr);
}
