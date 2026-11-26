#pragma once
#include "resources/DXResource.h"
#include "utils/Light.h"
#include <vector>

MAKE_SMART_COM_POINTER(ID3D12Device);

class LightResource :
    public DXResource
{
public:
    LightResource(ID3D12Device* device);
    virtual ~LightResource() = default;

    void updateLights(const std::vector<PointLight>& newLights);
    const UINT getPointLightsCount() const { return static_cast<UINT>(pointLights.size()); }

private:
    ID3D12DevicePtr device = nullptr;
    std::vector<PointLight> pointLights;
    size_t bufferCapacity = 0;
};
