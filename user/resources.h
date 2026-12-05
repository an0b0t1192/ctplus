#pragma once
#ifndef __ANDROID__
#include <d3d11.h>
#endif

struct Resource {
    HRSRC hResInfo;
    HGLOBAL hResData;
    LPVOID pointerToResource;
    DWORD sizeOfResource;

    Resource(int32_t id);
};

struct D3D11Image {
#ifdef __ANDROID__
    void* shaderResourceView = nullptr;
    int32_t imageWidth = 0;
    int32_t imageHeight = 0;

    D3D11Image(Resource resource, void* pDevice);
#else
    ID3D11ShaderResourceView* shaderResourceView;
    int32_t imageWidth;
    int32_t imageHeight;

    D3D11Image(Resource resource, ID3D11Device* pDevice);
#endif
};