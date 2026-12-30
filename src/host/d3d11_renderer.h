#pragma once

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include "layout.h"

#include <string>

class D3D11Renderer final
{
public:
    bool Initialise(HWND window, std::wstring& error);
    bool Resize(UINT width, UINT height);
    void Render(ID3D11ShaderResourceView* desktopTexture = nullptr, bool singleSource = false,
        ID3D11ShaderResourceView* remoteTexture = nullptr);
    [[nodiscard]] bool WaitForFrame() const noexcept;
    [[nodiscard]] bool SetLayout(const mosaic::layout::Layout& layout);

    [[nodiscard]] bool IsReady() const noexcept;
    [[nodiscard]] ID3D11Device* GetDevice() const noexcept;
    [[nodiscard]] UINT OutputWidth() const noexcept;
    [[nodiscard]] UINT OutputHeight() const noexcept;
    [[nodiscard]] ID3D11DeviceContext* GetContext() const noexcept;

private:
    bool CreateRenderTarget();

    void DrawRegion(
        float x,
        float y,
        float width,
        float height,
        float red,
        float green,
        float blue, bool useTexture);

    mosaic::layout::Layout layout_ = mosaic::layout::CreateDefaultLayout();

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swapChain_;
    Microsoft::WRL::ComPtr<IDXGISwapChain2> swapChain2_;
    HANDLE frameLatencyWaitableObject_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> renderTarget_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constantsBuffer_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> samplerState_;

    UINT width_ = 0;
    UINT height_ = 0;
};
